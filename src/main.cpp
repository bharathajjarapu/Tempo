#include "winui.hpp"
#include <limits>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.UI.Text.h>
#include <cmath>
#include <source_location>
#include "settings.hpp"
#include "audio.hpp"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using namespace std::chrono_literals;
using Key = Windows::System::VirtualKey;

namespace
{
bool verifying;
int status = 1;

double now()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

array_view<uint8_t const> resource(int id)
{
    auto entry = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!entry) throw hresult_error(E_FAIL, L"Missing embedded resource");
    auto bytes = static_cast<const uint8_t*>(LockResource(LoadResource(nullptr, entry)));
    return {bytes, bytes + SizeofResource(nullptr, entry)};
}

struct App : ApplicationT<App, Markup::IXamlMetadataProvider>
{
    XamlTypeInfo::XamlControlsXamlMetaDataProvider metadata;
    Markup::IXamlType GetXamlType(Windows::UI::Xaml::Interop::TypeName const& t)
    {
        return metadata.GetXamlType(t);
    }
    Markup::IXamlType GetXamlType(hstring const& name) { return metadata.GetXamlType(name); }
    auto GetXmlnsDefinitions() { return metadata.GetXmlnsDefinitions(); }

    // Names of the mutually exclusive elements under the title bar.
    static constexpr auto Typing = L"Typing";
    static constexpr auto Results = L"Results";
    static constexpr auto SettingsView = L"Settings";
    static constexpr auto About = L"About";

    Settings prefs;
    Session session{prefs};
    Audio audio;
    Window window{nullptr};
    Grid root{nullptr};
    Microsoft::UI::Dispatching::DispatcherQueueTimer timer{nullptr};
    TextBlock display{nullptr};
    Microsoft::UI::Composition::Visual caret{nullptr};
    Microsoft::UI::Composition::Vector3KeyFrameAnimation glide{nullptr};
    Microsoft::UI::Composition::ScalarKeyFrameAnimation blink{nullptr};
    Media::Brush dim{nullptr}, good{nullptr}, bad{nullptr};
    const wchar_t* view = Typing;
    bool confirming = false;
    float advance = 0, caretTop = 0;
    std::vector<float> positions;
    static constexpr int CompactHeight = 288;
    int ceiling = 20, pageRows = 3;
    double zoom = 1;

    template <class T = FrameworkElement> T get(const wchar_t* name) { return root.FindName(name).as<T>(); }
    void visible(const wchar_t* name, bool show)
    {
        get(name).Visibility(show ? Visibility::Visible : Visibility::Collapsed);
    }
    bool shown(const wchar_t* name) { return get(name).Visibility() == Visibility::Visible; }
    void text(const wchar_t* name, const hstring& value) { get<TextBlock>(name).Text(value); }

    void OnLaunched(LaunchActivatedEventArgs const&)
    try
    {
        Resources().MergedDictionaries().Append(XamlControlsResources());
        auto xaml = resource(120);
        auto markup = std::string_view(reinterpret_cast<const char*>(xaml.data()), xaml.size());
        if (markup.starts_with("\xef\xbb\xbf")) markup.remove_prefix(3);
        root = Markup::XamlReader::Load(to_hstring(markup)).as<Grid>();
        if (verifying)
        {
            wchar_t module[MAX_PATH]{};
            auto library = GetModuleHandleW(L"Microsoft.UI.Xaml.dll");
            if (!library || !GetModuleFileNameW(library, module, MAX_PATH))
                throw hresult_error(E_FAIL, L"WinUI module not loaded");
            fwprintf(stderr, L"WinUI runtime: %ls\n", module);
            initialize();
            reset();
            verify();
            fwprintf(stderr, L"WinUI checks passed\n");
            status = 0;
            Exit();
            return;
        }
        prefs.load();
        window = Window();
        window.Title(L"ArcType");
        window.Content(root);
        window.SystemBackdrop(Media::MicaBackdrop());
        window.ExtendsContentIntoTitleBar(true);
        auto bar = get(L"Bar");
        window.SetTitleBar(bar);
        root.SizeChanged([this](auto const&, auto const&) { layout(); });
        get(L"Status").SizeChanged([this](auto const&, auto const&) { layout(); });
        bar.Loaded([this](auto const&, auto const&) {
            root.XamlRoot().Changed([this](auto const&, auto const&) { layout(); });
            layout();
        });
        initialize();
        place();
        window.Activated([this](auto const&, auto const& e) {
            if (e.WindowActivationState() == WindowActivationState::Deactivated)
                pause();
            else
                focus();
        });
        window.Closed([this](auto const&, auto const&) { close(); });
        window.Activate();
        audio.load(prefs.pack);
        status = 0;
    }
    catch (hresult_error const& ex)
    {
        report(ex);
        Exit();
    }

    static void report(hresult_error const& ex)
    {
        if (verifying)
            fwprintf(stderr, L"0x%08X %ls\n", unsigned(ex.code().value), ex.message().c_str());
        else
            MessageBoxW(nullptr, ex.message().c_str(), L"ArcType", MB_ICONERROR);
    }

    Windows::Graphics::RectInt32 titleRect(const wchar_t* name, double scale)
    {
        auto element = get(name);
        auto bounds = element.TransformToVisual(root).TransformBounds(
            {0, 0, float(element.ActualWidth()), float(element.ActualHeight())});
        int x = int(std::floor(bounds.X * scale)), y = int(std::floor(bounds.Y * scale));
        return {x, y, int(std::ceil((bounds.X + bounds.Width) * scale)) - x,
                int(std::ceil((bounds.Y + bounds.Height) * scale)) - y};
    }

    std::vector<Windows::Graphics::RectInt32> interactiveRegions(double scale)
    {
        std::vector<Windows::Graphics::RectInt32> regions{titleRect(L"MenuButton", scale)};
        if (shown(L"Back")) regions.push_back(titleRect(L"Back", scale));
        if (shown(L"Options") && Grid::GetRow(get(L"Status")) == 0)
        {
            regions.push_back(titleRect(L"Mode", scale));
            regions.push_back(titleRect(L"Time", scale));
        }
        return regions;
    }

    void layout()
    {
        double width = root.ActualWidth();
        if (!width) return;
        auto status = get(L"Status");
        auto scale = window && root.XamlRoot() ? root.XamlRoot().RasterizationScale() : 1.;
        double inset = window ? std::max(144., window.AppWindow().TitleBar().RightInset() / scale) : 144.;
        int row = width < 2 * (inset + 12) + std::max(228., status.ActualWidth()) ? 1 : 0;
        if (Grid::GetRow(status) != row) Grid::SetRow(status, row);
        if (window && root.IsLoaded())
        {
            auto app = window.AppWindow();
            auto client = app.ClientSize();
            int height = int(std::ceil((CompactHeight + row * 40) * scale));
            if (auto presenter = app.Presenter().try_as<Microsoft::UI::Windowing::OverlappedPresenter>())
            {
                int minHeight = height + app.Size().Height - client.Height;
                auto current = presenter.PreferredMinimumHeight();
                if (!current || current.Value() != minHeight)
                {
                    presenter.PreferredMinimumWidth(int(360 * scale));
                    presenter.PreferredMinimumHeight(minHeight);
                }
            }
            if (prefs.compact || client.Height < height)
            {
                prefs.compact = false;
                app.ResizeClient({client.Width, height});
            }
        }
        refreshBar();
        if (view == SettingsView) sizeSettings();
        if (display) sizePassage(width, root.ActualHeight() - (row + 1) * 40);
    }

    void sizePassage(double width, double height)
    {
        // Reserve the shortcut and margins. Scale the caret and text as one unit.
        height -= 48;
        double available = width - std::max(48., width * .06);
        zoom = std::clamp(1 + std::min((width - 520) / 1200, (height - 200) / 1100), 1., 2.5);
        auto line = display.LineHeight();
        // Leave an extra line of breathing room on each side of the passage.
        pageRows = std::max(3, int(std::round(height * .8 / (line * zoom))) - 2);
        auto page = get(L"Page");
        page.Width(available / zoom);
        double passage = pageRows * line * zoom;
        get<StackPanel>(Typing).Spacing(10 + std::clamp((height - passage) * .2, 0., 20.));
        bool changed = advance && view == Typing && session.test.resize(int(page.Width() / advance), pageRows);
        fitPassage();
        if (changed)
        {
            draw();
            positionCaret();
        }
    }

    void fitPassage()
    {
        double height = (advance ? session.test.visibleLines() : pageRows) * display.LineHeight();
        get(L"Page").Height(height);
        get(L"Passage").Height(height * zoom);
    }

    void refreshBar()
    {
        // Wait for the visible controls to be arranged before calculating hit targets.
        if (window) root.DispatcherQueue().TryEnqueue([this] { updateTitleBar(); });
    }

    void updateTitleBar()
    {
        // Windows treats the whole title bar as draggable unless controls opt out.
        using namespace Microsoft::UI::Input;
        if (!root.IsLoaded() || !root.XamlRoot()) return;
        auto regions = interactiveRegions(root.XamlRoot().RasterizationScale());
        for (const auto& r : regions)
            if (r.Width <= 0 || r.Height <= 0) return;
        auto source = InputNonClientPointerSource::GetForWindowId(window.AppWindow().Id());
        source.SetRegionRects(NonClientRegionKind::Passthrough, regions);
    }

    void place()
    {
        auto app = window.AppWindow();
        auto r = prefs.bounds;
        if (r.left >= -100000 && r.top >= -100000 && r.right <= 100000 && r.bottom <= 100000 && r.right > r.left &&
            r.bottom > r.top && r.right - r.left <= 12000 && r.bottom - r.top <= 12000 &&
            MonitorFromPoint({r.left + 50, r.top + 20}, MONITOR_DEFAULTTONULL))
        {
            app.MoveAndResize({r.left, r.top, r.right - r.left, r.bottom - r.top});
            return;
        }
        using namespace Microsoft::UI::Windowing;
        prefs.compact = true;
        auto area = DisplayArea::GetFromWindowId(app.Id(), DisplayAreaFallback::Primary).WorkArea();
        int width = std::min(area.Width, MulDiv(700, GetDpiForSystem(), 96));
        int height = std::min(area.Height, MulDiv(CompactHeight + 16, GetDpiForSystem(), 96));
        app.MoveAndResize({area.X + (area.Width - width) / 2, area.Y + (area.Height - height) / 2, width, height});
    }

    void close()
    {
        using namespace Microsoft::UI::Windowing;
        timer.Stop();
        auto app = window.AppWindow();
        auto presenter = app.Presenter().try_as<OverlappedPresenter>();
        if (presenter && presenter.State() == OverlappedPresenterState::Restored)
        {
            auto p = app.Position();
            auto s = app.Size();
            prefs.bounds = {p.X, p.Y, p.X + s.Width, p.Y + s.Height};
        }
        prefs.save();
    }

    void initialize()
    {
        root.RequestedTheme(ElementTheme(prefs.theme));
        display = get<TextBlock>(L"Display");
        theme();

        timer = root.DispatcherQueue().CreateTimer();
        timer.Interval(500ms);
        timer.Tick([this](auto const&, auto const&) { tick(now()); });

        setupCaret();
        bindControls();
    }

    void setupCaret()
    {
        Hosting::ElementCompositionPreview::SetIsTranslationEnabled(get(L"Caret"), true);
        caret = Hosting::ElementCompositionPreview::GetElementVisual(get(L"Caret"));
        auto compositor = caret.Compositor();
        glide = compositor.CreateVector3KeyFrameAnimation();
        auto ease = compositor.CreateCubicBezierEasingFunction({.33f, .20f}, {.67f, .80f});
        glide.InsertExpressionKeyFrame(1, L"target", ease);
        blink = compositor.CreateScalarKeyFrameAnimation();
        blink.Duration(1s);
        blink.IterationBehavior(Microsoft::UI::Composition::AnimationIterationBehavior::Forever);
        blink.InsertKeyFrame(0, 1);
        blink.InsertKeyFrame(.5f, .25f);
        blink.InsertKeyFrame(1, 1);
    }

    void bindControls()
    {
        auto mode = get<ComboBox>(L"Mode"), time = get<ComboBox>(L"Time"), pack = get<ComboBox>(L"Pack");
        mode.SelectedIndex(prefs.mode);
        time.SelectedIndex(prefs.duration);
        pack.SelectedIndex(prefs.pack);
        auto appearance = get<ComboBox>(L"Theme");
        appearance.SelectedIndex(prefs.theme);
        appearance.SelectionChanged([this](auto const&, auto const&) {
            int index = get<ComboBox>(L"Theme").SelectedIndex();
            if (index < 0) return;
            prefs.theme = index;
            root.RequestedTheme(ElementTheme(index));
            theme();
        });
        auto smooth = get<ToggleSwitch>(L"Smooth");
        smooth.IsOn(prefs.smooth);
        auto duration = get<Slider>(L"Glide");
        duration.Value(prefs.glideMs);
        updateGlide();
        smooth.Toggled([this](auto const&, auto const&) {
            prefs.smooth = get<ToggleSwitch>(L"Smooth").IsOn();
            updateGlide();
        });
        duration.ValueChanged([this](auto const&, auto const& e) {
            prefs.glideMs = int(e.NewValue() + .5);
            updateGlide();
        });
        auto level = get<Slider>(L"Level");
        level.Value(prefs.volume);
        updateVolume();
        auto change = [this](auto const&, auto const&) {
            auto mode = get<ComboBox>(L"Mode");
            auto time = get<ComboBox>(L"Time");
            if (time.SelectedIndex() < 0 || mode.SelectedIndex() < 0) return;
            prefs.duration = time.SelectedIndex();
            prefs.mode = mode.SelectedIndex();
            reset();
        };
        mode.SelectionChanged(change);
        time.SelectionChanged(change);
        auto refocus = [this](auto const&, auto const&) { focus(); };
        mode.DropDownClosed(refocus);
        time.DropDownClosed(refocus);
        get<Button>(L"MenuButton").Flyout().Closed(refocus);
        pack.SelectionChanged([this](auto const&, auto const&) {
            int index = get<ComboBox>(L"Pack").SelectedIndex();
            if (index < 0 || index == prefs.pack) return;
            prefs.pack = index;
            updateVolume();
            if (!verifying) audio.load(index);
        });
        level.ValueChanged([this](auto const&, auto const& e) {
            prefs.volume = int(e.NewValue() + .5);
            updateVolume();
        });

        auto restart = [this](auto const&, auto const&) { reset(); };
        get<MenuFlyoutItem>(L"RestartAction").Click(restart);
        get<Button>(L"ContinueAction").Click(restart);
        get<Button>(L"Back").Click(restart);
        get<Button>(L"RepeatButton").Click([this](auto const&, auto const&) { reset(true); });
        get(L"Results").SizeChanged([this](auto const&, auto const&) { sizeResults(); });
        auto chart = get(L"Chart");
        chart.SizeChanged([this](auto const&, auto const&) { plot(); });
        chart.PointerMoved([this](auto const& sender, auto const& e) {
            auto canvas = sender.template as<FrameworkElement>();
            auto x = e.GetCurrentPoint(canvas).Position().X;
            inspect(x, float(canvas.ActualWidth()));
        });
        chart.PointerExited([this](auto const&, auto const&) { visible(L"Tip", false); });
        get<MenuFlyoutItem>(L"SettingsAction").Click([this](auto const&, auto const&) { show(SettingsView); });
        get<MenuFlyoutItem>(L"AboutAction").Click([this](auto const&, auto const&) { about(); });

        root.CharacterReceived([this](auto const&, auto const& e) {
            if (root.FocusState() == FocusState::Unfocused) return;
            auto c = e.Character();
            if (c >= 32 && !(c >= 127 && c < 160) && input(c, now())) e.Handled(true);
        });
        root.PreviewKeyDown([this](auto const&, auto const& e) {
            bool typing = root.FocusState() != FocusState::Unfocused;
            if (e.Key() == Key::F6)
            {
                prompt(false);
                if (typing)
                    get<Control>(L"MenuButton").Focus(FocusState::Keyboard);
                else
                    focus();
                e.Handled(true);
            }
            else if (typing && e.Key() == Key::Tab && press(e.Key(), now()))
                e.Handled(true);
        });
        root.KeyDown([this](auto const&, auto const& e) {
            if (e.Key() == Key::Tab || e.Handled()) return;
            if ((root.FocusState() != FocusState::Unfocused || e.Key() == Key::Escape) && press(e.Key(), now()))
                e.Handled(true);
        });
        get(L"Typing").PointerPressed([this](auto const&, auto const&) { focus(); });
        root.ActualThemeChanged([this](auto const&, auto const&) {
            theme();
            if (advance && view == Typing) draw();
        });
        // Measure the font after the window has applied its display scale.
        root.Loaded([this](auto const&, auto const&) { root.DispatcherQueue().TryEnqueue([this] { reset(); }); });
    }

    void focus()
    {
        root.DispatcherQueue().TryEnqueue([this] { root.Focus(FocusState::Keyboard); });
    }

    void theme()
    {
        // A direct resource lookup can follow the system palette instead of the window override.
        HIGHCONTRASTW contrast{sizeof(contrast)};
        SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
        auto active = root.RequestedTheme() == ElementTheme::Default ? root.ActualTheme() : root.RequestedTheme();
        auto key = (contrast.dwFlags & HCF_HIGHCONTRASTON) ? L"HighContrast"
                   : active == ElementTheme::Dark          ? L"Dark"
                                                           : L"Light";
        auto colors = root.Resources().ThemeDictionaries().Lookup(box_value(key)).as<ResourceDictionary>();
        good = colors.Lookup(box_value(L"Correct")).as<Media::Brush>();
        bad = colors.Lookup(box_value(L"Wrong")).as<Media::Brush>();
        dim = colors.Lookup(box_value(L"Pending")).as<Media::Brush>();
    }

    void show(const wchar_t* target, bool running = false)
    {
        prompt(false);
        view = target;
        for (auto name : {Typing, Results, SettingsView, About})
            visible(name, name == view);
        visible(L"Options", (view == Typing && !running) || view == Results);
        visible(L"Clock", running);
        visible(L"Status", view == Typing || view == Results);
        visible(L"Back", view == SettingsView || view == About);
        if (view == SettingsView) sizeSettings();
        refreshBar();
        if (view != Typing) timer.Stop();
    }

    void sizeSettings()
    {
        double room = std::clamp((root.ActualHeight() - 288) / 200, 0., 1.);
        auto body = get<StackPanel>(L"Preferences");
        body.Margin({0, 8 * room, 0, 8 * room});
        body.Spacing(8 + 8 * room);
        get<TextBlock>(L"Heading").FontSize(20 + 8 * room);
        auto controls = get<Grid>(L"Controls");
        double inset = root.ActualWidth() < 480 ? 10 : 20;
        controls.Padding({inset, 0, inset, 0});
        for (auto row : controls.RowDefinitions())
            row.MinHeight(40 + 24 * room);
    }

    void updateGlide()
    {
        glide.Duration(std::chrono::milliseconds(prefs.glideMs));
        get<Slider>(L"Glide").IsEnabled(prefs.smooth);
        text(L"GlideTime", prefs.smooth ? to_hstring(prefs.glideMs) + L" ms" : L"Off");
    }

    void updateVolume()
    {
        get<Slider>(L"Level").IsEnabled(prefs.pack != 0);
        text(L"Volume", prefs.pack ? to_hstring(prefs.volume) + L"%" : L"Off");
    }

    void about()
    {
        show(About);
        auto logo = get<Image>(L"Logo");
        if (logo.Source()) return;
        Media::Imaging::BitmapImage image;
        logo.Source(image);
        loadLogo(image);
    }

    static fire_and_forget loadLogo(Media::Imaging::BitmapImage image)
    {
        try
        {
            Windows::Storage::Streams::InMemoryRandomAccessStream stream;
            Windows::Storage::Streams::DataWriter writer(stream);
            writer.WriteBytes(resource(121));
            co_await writer.StoreAsync();
            stream.Seek(0);
            co_await image.SetSourceAsync(stream);
        }
        catch (hresult_error const&)
        {
            // Keep the About text visible if the icon fails to load.
        }
    }

    void reset(bool repeat = false)
    {
        timer.Stop();
        if (!advance)
        {
            // Align the natural font cell to the baseline of a spaced line.
            constexpr float infinity = std::numeric_limits<float>::infinity();
            auto height = display.LineHeight();
            display.Text(std::wstring(40, L'M'));
            display.LineHeight(0);
            display.Measure({infinity, infinity});
            advance = display.DesiredSize().Width / 40;
            auto natural = display.BaselineOffset();
            float cell = display.DesiredSize().Height;
            display.LineHeight(height);
            display.Measure({infinity, infinity});
            caretTop = float(display.BaselineOffset() - natural + (cell - get(L"Caret").Height()) / 2);
        }
        auto page = get(L"Page");
        session = Session(prefs, int(page.Width() / advance), pageRows, repeat ? session.seed : newSeed());
        fitPassage();
        updateClock(0);
        show(Typing);
        draw();
        caret.StartAnimation(L"Opacity", blink);
        positionCaret();
        focus();
    }

    void positionCaret()
    {
        caret.StopAnimation(L"Translation");
        caret.Properties().InsertVector3(L"Translation", caretTarget());
    }

    // Leaving the window stops the clock until the next character.
    void pause()
    {
        prompt(false);
        const double t = now();
        if (view != Typing || tick(t)) return;
        session.pause(t);
        timer.Stop();
    }

    void prompt(bool armed)
    {
        if (confirming == armed) return;
        confirming = armed;
        if (view == Typing)
        {
            visible(L"TabHint", !armed);
            visible(L"ConfirmHint", armed);
        }
        else
        {
            visible(L"Warmup", !armed);
            visible(L"RestartPrompt", armed);
        }
    }

    bool press(Key key, double t)
    {
        if (key == Key::Tab && (view == Typing || view == Results))
        {
            prompt(true);
            return true;
        }
        if (confirming)
        {
            prompt(false);
            if (key == Key::Enter) reset();
            if (key == Key::Enter || key == Key::Escape) return true;
        }
        if (key == Key::Escape)
        {
            reset();
            return true;
        }
        if (key != Key::Back || view != Typing || !session.test.cursor() || expired(t)) return false;
        const int first = session.test.first();
        session.test.backspace();
        if (session.words) updateClock(t);
        update(first, session.test.cursor());
        audio.play(prefs, 4);
        return true;
    }

    bool input(wchar_t c, double t)
    {
        prompt(false);
        if (view != Typing || expired(t)) return false;
        if (!session.running)
        {
            session.resume(t);
            timer.Start();
            show(Typing, true);
            caret.StopAnimation(L"Opacity");
            caret.Opacity(1);
        }
        const int first = session.test.first();
        const bool hit = session.test.type(c);
        if (session.test.complete())
            expired(t);
        else
        {
            update(first, session.test.cursor() - 1);
            if (session.words && session.test.text[session.test.cursor() - 1] == L' ') updateClock(t);
        }
        audio.play(prefs, hit ? -1 : 3);
        return true;
    }

    void paint(Documents::Inline const& run, int index)
    {
        using Windows::UI::Text::TextDecorations;
        bool typed = index < session.test.cursor();
        bool wrong = typed && !session.test.hit(index);
        run.Foreground(wrong ? bad : typed ? good : dim);
        run.TextDecorations(wrong ? TextDecorations::Underline : TextDecorations::None);
    }

    void draw()
    {
        auto& test = session.test;
        auto runs = display.Inlines();
        // Reuse the visible runs when scrolling. A normal keystroke only recolors one.
        const auto count = uint32_t(test.end() - test.first());
        for (auto size = runs.Size(); size > count; --size)
            runs.RemoveAtEnd();
        for (auto size = runs.Size(); size < count; ++size)
            runs.Append(Documents::Run());
        // Expand only spaces. Cap the gap on short lines so words stay grouped.
        positions.resize(count);
        float em = float(display.FontSize()) / 1000;
        int columns = int(get(L"Page").Width() / advance);
        for (int row = 0; row < test.visibleLines(); ++row)
        {
            int start = test.lineStart(row), end = test.lineStart(row + 1) - 1;
            int spaces = int(std::count(test.text.begin() + start, test.text.begin() + end, L' '));
            float extra = (columns - (end - start)) * advance;
            int spacing =
                spaces && end < int(test.text.size()) ? int(std::min(advance * .5f, extra / spaces) / em) : 0;
            float x = 0;
            for (int i = start; i <= end && i < test.end(); ++i)
            {
                auto run = runs.GetAt(i - test.first()).as<Documents::Run>();
                int gap = i != end && test.text[i] == L' ' ? spacing : 0;
                run.Text(i == end ? L"\n" : std::wstring(1, test.text[i]));
                run.CharacterSpacing(gap);
                paint(run, i);
                positions[i - test.first()] = x;
                x += advance + gap * em;
            }
        }
    }

    Windows::Foundation::Numerics::float3 caretTarget() const
    {
        auto& test = session.test;
        return {positions[test.cursor() - test.first()], test.row() * float(display.LineHeight()) + caretTop, 0};
    }

    void update(int previousFirst, int index)
    {
        auto& test = session.test;
        if (previousFirst != test.first())
            draw();
        else
            paint(display.Inlines().GetAt(index - previousFirst), index);
        if (!prefs.smooth) return positionCaret();
        glide.SetVector3Parameter(L"target", caretTarget());
        caret.StartAnimation(L"Translation", glide);
    }

    bool expired(double t)
    {
        if (!session.tick(t, prefs)) return false;
        finish();
        return true;
    }

    // Returns true when this call ends the test.
    bool tick(double t)
    {
        if (!session.running) return false;
        if (expired(t)) return true;
        if (!session.words) updateClock(t);
        return false;
    }

    void updateClock(double t)
    {
        text(L"Clock", session.words ? to_hstring(session.test.word()) + L" / " + to_hstring(session.words)
                                     : to_hstring(session.limit - int(session.seconds(t))));
    }

    void finish()
    {
        if (session.record) prefs.save();
        const int rate = session.rate();
        text(L"Speed", to_hstring(rate));
        visible(L"Star", session.record);
        const double accuracy = session.test.accuracy();
        wchar_t percent[16];
        swprintf_s(percent, accuracy == 100 ? L"100%%" : accuracy >= 99.95 ? L">99.9%%" : L"%.1f%%", accuracy);
        text(L"Accuracy", percent);
        text(L"Record", to_hstring(prefs.best()));
        text(L"Final", L"Final " + to_hstring(rate) + L" WPM");
        const auto& samples = session.samples;
        bool graph = samples.size() >= 2;
        visible(L"Panel", graph);
        visible(L"Summary", !graph);
        if (!graph)
            text(L"Summary", to_hstring(session.test.retained()) + L" correct characters out of " +
                                 to_hstring(session.test.cursor()));
        int peak = samples.empty() ? 0 : *std::max_element(samples.begin(), samples.end());
        text(L"Peak", L"3 s peak \u00b7 " + to_hstring(peak));
        // The opening sprint can put the final score above every rolling sample.
        ceiling = std::max(20, (std::max(rate, peak) + 19) / 20 * 20);
        text(L"Max", to_hstring(ceiling));
        text(L"Mid", to_hstring(ceiling / 2));
        show(Results);
        sizeResults();
        plot();
    }

    void sizeResults()
    {
        auto results = get<Grid>(Results);
        double width = results.ActualWidth(), height = results.ActualHeight();
        if (!width || !height) return;
        auto keys = get(L"RestartPrompt");
        bool stack = width < 456;
        Grid::SetRow(keys, stack ? 1 : 0);
        Grid::SetColumnSpan(keys, stack ? 2 : 1);
        keys.Margin({0, stack ? 6. : 0., 0, 0});
        bool narrow = width < 400;
        bool roomy = height >= 360 && width >= 560;
        // In short windows the dashed reference label shares the graph header.
        bool compact = height < 320;
        auto legend = get(L"Legend");
        Grid::SetRow(legend, compact ? 0 : 3);
        legend.HorizontalAlignment(compact && !narrow ? HorizontalAlignment::Center : HorizontalAlignment::Left);
        legend.Margin(compact ? Thickness{0, 0, 0, 4} : Thickness{0, 4, 0, 0});
        visible(L"Series", !compact);
        visible(L"ChartTitle", !compact || !narrow);
        double gap = roomy ? 16 : 8;
        results.RowSpacing(roomy ? 12 : 8);
        results.Padding({roomy ? 12. : 0., compact ? 4. : gap, roomy ? 12. : 0., gap});
        get<Grid>(L"Panel").Padding({gap + 4, gap, gap + 4, gap});
        double size = std::clamp(std::min(width / 18, height / 9), 20., 48.);
        for (auto name : {L"Speed", L"Accuracy", L"Record"})
            get<TextBlock>(name).FontSize(size);
        text(L"SpeedLabel", narrow ? L"WPM" : L"Words per minute");
        if (session.words)
        {
            wchar_t duration[48];
            swprintf_s(duration, L"%.1f s", session.elapsed);
            text(L"Warmup", duration);
        }
        else
            text(L"Warmup", narrow ? L"2 s warmup" : L"First 2 s excluded from peak");
    }

    void plot()
    {
        auto chart = get(L"Chart");
        const float width = float(chart.ActualWidth()), height = float(chart.ActualHeight());
        const auto& samples = session.samples;
        if (view != Results || samples.size() < 2 || width <= 0 || height <= 0) return;
        visible(L"Tip", false);
        visible(L"Guides", height > 180);
        auto average = get<Shapes::Line>(L"Average");
        average.X2(width);
        average.Y1(height * (1. - double(session.rate()) / ceiling));
        average.Y2(average.Y1());
        Media::PointCollection line, area;
        area.Append({0, height});
        for (size_t i = 0; i < samples.size(); ++i)
        {
            Windows::Foundation::Point point{width * i / (samples.size() - 1),
                                             height - samples[i] * height / ceiling};
            line.Append(point);
            area.Append(point);
        }
        area.Append({width, height});
        get<Shapes::Polyline>(L"Line").Points(line);
        get<Shapes::Polygon>(L"Area").Points(area);

        // Retain both endpoints and thin intermediate labels when the chart narrows.
        auto ticks = get<Canvas>(L"Times").Children();
        int steps = int(samples.size()) - 1;
        int index = 0;
        float last = -100;
        for (int step = 0;; step = std::min(steps, step + 10))
        {
            float x = width * step / steps;
            if (step != steps && (x - last < 42 || width - x < 42)) continue;
            if (ticks.Size() == unsigned(index)) ticks.Append(TextBlock());
            auto label = ticks.GetAt(index++).as<TextBlock>();
            label.FontSize(12);
            label.Opacity(.8);
            label.Text(sampleTime(step) + L"s");
            label.Measure({100, 32});
            float w = label.DesiredSize().Width;
            Canvas::SetLeft(label, std::min(x - w / 2, width + 10 - w));
            last = x;
            if (step == steps) break;
        }
        while (ticks.Size() > unsigned(index))
            ticks.RemoveAtEnd();
    }

    static hstring sampleTime(size_t i)
    {
        return to_hstring(Session::warmup + Session::window + i / 2) + (i % 2 ? L".5" : L"");
    }

    void inspect(float x, float width)
    {
        const auto& samples = session.samples;
        if (samples.size() < 2 || width <= 0) return;
        auto i = size_t(std::round(std::clamp(x / width, 0.f, 1.f) * (samples.size() - 1)));
        text(L"Reading", sampleTime(i) + L" s  " + to_hstring(samples[i]) + L" WPM");
        auto tip = get(L"Tip");
        tip.Visibility(Visibility::Visible);
        tip.Measure({width, 64});
        Canvas::SetLeft(tip, std::clamp(x + 10.f, 0.f, std::max(0.f, width - tip.DesiredSize().Width)));
    }

    void verify();
};

#include "../tests/verify.hpp"
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR args, int)
{
    if (*args)
    {
        int count = 0;
        auto argv = CommandLineToArgvW(GetCommandLineW(), &count);
        verifying = argv && count == 2 && std::wstring_view(argv[1]) == L"--verify";
        LocalFree(argv);
        if (!verifying) return 2;
    }
    if (verifying)
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        fwprintf(stderr, L"Checking WinUI\n");
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try
    {
        PACKAGE_VERSION minimum{};
        minimum.Major = 2;
        minimum.Minor = 7;
        minimum.Build = 2;
        PWSTR id = nullptr;
        check_hresult(TryCreatePackageDependency(nullptr, L"Microsoft.WindowsAppRuntime.2_8wekyb3d8bbwe", minimum,
                                                 PackageDependencyProcessorArchitectures_None,
                                                 PackageDependencyLifetimeKind_Process, nullptr,
                                                 CreatePackageDependencyOptions_None, &id));
        PACKAGEDEPENDENCY_CONTEXT context{};
        auto result = AddPackageDependency(id, 0, AddPackageDependencyOptions_None, &context, nullptr);
        HeapFree(GetProcessHeap(), 0, id);
        check_hresult(result);
        init_apartment(apartment_type::single_threaded);
        Application::Start([](auto const&) { make<App>(); });
    }
    catch (hresult_error const& ex)
    {
        App::report(ex);
    }
    return status;
}

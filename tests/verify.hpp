void App::verify()
{
    auto check = [](bool ok, std::source_location at = std::source_location::current()) {
        if (!ok) throw hresult_error(E_FAIL, L"Check failed at verify.hpp:" + to_hstring(at.line()));
    };
    // Title bar shows exactly one of the options, clock and restart prompt, or none.
    auto bar = [&](const wchar_t* name) {
        for (auto item : {L"Options", L"Clock"})
            if (shown(item) != (name && !wcscmp(item, name))) return false;
        return true;
    };
    auto only = [&](const wchar_t* name) {
        for (auto item : {Typing, Results, SettingsView, About})
            if (shown(item) != (item == name)) return false;
        return view == name;
    };
    auto label = [&](const wchar_t* name) { return get<TextBlock>(name).Text(); };

    Settings imported;
    imported.importConfig(R"({"Time":60,"Mode":"Numbers","Best":82,"Sound":"Retro","Volume":0.42})");
    check(imported.limit() == 60 && imported.mode == 2 && imported.legacyBest == 82 && imported.pack == 2 &&
          imported.volume == 42);
    wchar_t dir[MAX_PATH], file[MAX_PATH];
    check(GetTempPathW(MAX_PATH, dir) && GetTempFileNameW(dir, L"tmp", 0, file));
    Settings defaults;
    defaults.path = file;
    defaults.readFile(dir);
    check(defaults.glideMs == 80);
    imported.path = file;
    imported.theme = 2;
    imported.smooth = false;
    imported.glideMs = 210;
    imported.best() = 91;
    imported.save();
    imported.duration = 6;
    imported.best() = 65;
    imported.save();
    Settings saved;
    saved.path = file;
    saved.readFile(dir);
    wchar_t old[MAX_PATH];
    check(GetTempFileNameW(dir, L"tmp", 0, old));
    check(WritePrivateProfileSectionW(L"ArcType", L"Theme=1\0Best.0.0=72\0Best.2.6=98\0", old));
    Settings migrated;
    migrated.path = file;
    migrated.importSettings(old);
    migrated.readFile(dir);
    check(migrated.theme == 2 && migrated.best() == 65);
    check(DeleteFileW(file));
    migrated.importSettings(old);
    migrated.readFile(dir);
    check(migrated.theme == 1 && migrated.records[0][0] == 72 && migrated.records[2][6] == 98);
    DeleteFileW(old);
    DeleteFileW(file);
    check(!saved.smooth && saved.glideMs == 210 && saved.theme == 2 && saved.mode == 2 && saved.words() == 100 &&
          saved.best() == 65 && saved.records[2][2] == 91 && saved.legacyBest == 82);
    for (int id = 100; id < 115; ++id)
    {
        int ch = 0;
        check(clip(id, ch).AudioBytes > 0);
    }

    auto arrange = [&](float width, float height = 0) {
        if (!height) height = CompactHeight + (width < 540 ? 40.f : 0.f);
        root.Measure({width, height});
        root.Arrange({0, 0, width, height});
        layout();
        root.Measure({width, height});
        root.Arrange({0, 0, width, height});
    };
    for (float width : {344.f, 360.f, 420.f, 560.f, 600.f, 700.f})
    {
        arrange(width);
        auto page = titleRect(L"Page", 1);
        auto hint = titleRect(L"Hint", 1);
        int header = width < 540 ? 80 : 40;
        check(page.Y >= header + 32 && page.Y <= header + 48);
        check(hint.Y - page.Y - page.Height >= 20);
        check(hint.Y + hint.Height <= root.ActualHeight());
        check(get(L"Page").ActualWidth() <= width - 32);
        check(titleRect(L"Time", 1).X + titleRect(L"Time", 1).Width <= width);
        for (double scale : {1., 1.25, 1.5, 2.})
        {
            auto regions = interactiveRegions(scale);
            if (width < 540)
            {
                check(regions.size() == 1 && titleRect(L"Mode", scale).Y >= 40 * scale);
                continue;
            }
            check(regions.size() == 3);
            auto menu = regions[0], mode = regions[1], time = regions[2];
            check(menu.Width > 0 && mode.Width >= 120 * scale && time.Width >= 100 * scale);
            check(menu.X + menu.Width < mode.X && mode.X + mode.Width < time.X);
            check(time.X + time.Width <= (width - 144) * scale);
        }
    }
    // Check the actual WinUI insertion point at both sides of each expanded space.
    for (int mode : {1, 2, 0})
    {
        get<ComboBox>(L"Mode").SelectedIndex(mode);
        for (float width : {344.f, 860.f, 1440.f})
        {
            arrange(width, 530);
            auto& test = session.test;
            check(test.cursor() == 0 && test.first() == 0);
            for (int row = 0; row < test.visibleLines(); ++row)
            {
                int start = test.lineStart(row), end = test.lineStart(row + 1) - 1;
                for (int i = start; i <= end; ++i)
                {
                    auto run = display.Inlines().GetAt(i);
                    auto r = run.ContentStart().GetCharacterRect(Documents::LogicalDirection::Forward);
                    check(std::abs(r.X - positions[i]) < .5f && std::abs(r.Y - row * display.LineHeight()) < 1);
                    if (i == end) break;
                    float step = positions[i + 1] - positions[i];
                    check(step <= advance * 1.501f);
                    if (test.text[i] != L' ') check(std::abs(step - advance) < .01f);
                }
                check(positions[end] <= get(L"Page").Width() + .1);
            }
        }
    }
    arrange(700);
    check(get(L"Bar").ActualHeight() == 40 && display.Inlines().Size() > 60 && advance > 0);
    for (auto key : {L"Dark", L"Light", L"HighContrast"})
    {
        auto colors = root.Resources().ThemeDictionaries().Lookup(box_value(key)).as<ResourceDictionary>();
        for (auto brush : {L"Pending", L"Correct", L"Wrong", L"MenuText", L"MenuFill"})
            check(colors.Lookup(box_value(brush)).as<Media::SolidColorBrush>().Color().A == 255);
    }
    auto menu = get<Button>(L"MenuButton");
    check(menu.Background().as<Media::SolidColorBrush>().Color().A == 255);
    check(menu.Foreground().as<Media::SolidColorBrush>().Color() !=
          menu.Background().as<Media::SolidColorBrush>().Color());
    check(menu.Content().as<StackPanel>().Children().Size() == 2);
    auto flyout = menu.Flyout().as<MenuFlyout>();
    check(flyout.Items().Size() == 4 && flyout.MenuFlyoutPresenterStyle());
    check(good != bad && dim != good);
    for (auto control : {L"MenuButton", L"Mode", L"Time", L"Pack", L"Level", L"ContinueAction"})
        check(get<Control>(control).IsTabStop());
    check(get<ComboBox>(L"Mode").Items().Size() == 3 && get<ComboBox>(L"Pack").Items().Size() == 4);
    check(only(Typing) && bar(L"Options") && label(L"Clock") == L"30" && glide.Duration() == 80ms &&
          caretTop > 0 && caretTop < display.LineHeight() / 2);

    // Tab prompt before and during a test.
    double t = now();
    check(input(L'#', t) && press(Key::Back, t));
    check(display.Inlines().GetAt(0).TextDecorations() == Windows::UI::Text::TextDecorations::None);
    reset();
    for (float width : {344.f, 560.f, 860.f})
    {
        arrange(width, 530);
        auto page = titleRect(L"Page", 1);
        auto hint = titleRect(L"Hint", 1);
        check(hint.Y - page.Y - page.Height >= 20);
        check(press(Key::Tab, t) && bar(L"Options"));
        arrange(width, 530);
        auto keys = titleRect(L"ConfirmHint", 1);
        check(shown(L"ConfirmHint") && !shown(L"TabHint") && keys.Width > 150 && keys.Width < width);
        check(keys.Y == hint.Y && keys.Height == hint.Height && titleRect(L"Page", 1).Y == page.Y);
        check(press(Key::Escape, t) && shown(L"TabHint") && !shown(L"ConfirmHint"));
    }
    arrange(700);
    check(input(L'#', t) && bar(L"Clock") && caret.Opacity() == 1);
    check(display.Inlines().GetAt(0).TextDecorations() == Windows::UI::Text::TextDecorations::Underline);
    check(display.Inlines().GetAt(0).Foreground() == bad && display.Inlines().GetAt(1).Foreground() == dim);
    press(Key::Tab, t);
    check(bar(L"Clock") && shown(L"ConfirmHint") && session.test.cursor() == 1);
    press(Key::Escape, t);
    check(bar(L"Clock") && session.test.cursor() == 1);
    press(Key::Tab, t);
    input(L'#', t);
    check(bar(L"Clock") && session.test.cursor() == 2);
    pause();
    check(!session.running && bar(L"Clock") && session.test.cursor() == 2);
    press(Key::Tab, t);
    press(Key::Enter, t);
    check(bar(L"Options") && !session.test.cursor());

    // Settings and About discard the test, and Esc starts another.
    input(L'#', t);
    show(SettingsView);
    check(shown(L"MenuButton") && !shown(L"Status"));
    check(only(SettingsView) && bar(nullptr) && !input(L'a', t) && !press(Key::Tab, t) && !press(Key::Back, t));
    get<Slider>(L"Level").Value(100);
    auto checkSettings = [&](float width, float height) {
        arrange(width, height);
        auto regions = interactiveRegions(1);
        check(regions.size() == 2 && regions[1].X + regions[1].Width <= regions[0].X);
        auto pack = titleRect(L"Pack", 1), level = titleRect(L"Level", 1), volume = titleRect(L"Volume", 1);
        check(pack.Width >= 104 && pack.X + pack.Width <= width);
        check(level.Width >= 90 && level.X + level.Width < volume.X && volume.X + volume.Width <= width);
        auto theme = titleRect(L"Theme", 1), smooth = titleRect(L"Smooth", 1);
        check(theme.Y >= 40 && theme.Y + theme.Height <= pack.Y && pack.Y + pack.Height <= level.Y);
        check(volume.Y + volume.Height < smooth.Y);
        check(theme.X == pack.X && theme.Width == pack.Width && smooth.X + smooth.Width <= width);
        auto centered = [&](const wchar_t* name, auto control) {
            auto caption = titleRect(name, 1);
            check(std::abs(caption.Y + caption.Height * .5 - control.Y - control.Height * .5) <= 1.5);
        };
        centered(L"ThemeLabel", theme);
        centered(L"SoundsLabel", pack);
        centered(L"VolumeLabel", level);
        centered(L"SmoothLabel", smooth);
        auto slider = titleRect(L"Glide", 1), value = titleRect(L"GlideTime", 1);
        centered(L"GlideLabel", slider);
        check(slider.X == level.X && slider.Width == level.Width && slider.X + slider.Width < value.X);
        check(smooth.Y + smooth.Height <= slider.Y && slider.Y + slider.Height <= height);
    };
    checkSettings(678, 395);
    checkSettings(344, 288);
    checkSettings(360, 328);
    checkSettings(560, 288);
    checkSettings(700, 450);
    for (float scale : {1.f, 1.25f, 1.5f, 1.75f, 2.f, 2.5f})
        checkSettings(1366 / scale, 768 / scale);
    checkSettings(3440, 1440);
    auto smooth = get<ToggleSwitch>(L"Smooth");
    auto duration = get<Slider>(L"Glide");
    check(smooth.IsOn() && duration.Value() == 80 && label(L"GlideTime") == L"80 ms");
    duration.Value(50);
    check(glide.Duration() == 50ms);
    duration.Value(300);
    check(glide.Duration() == 300ms && label(L"GlideTime") == L"300 ms");
    smooth.IsOn(false);
    check(!prefs.smooth && !duration.IsEnabled() && label(L"GlideTime") == L"Off");
    smooth.IsOn(true);
    check(prefs.smooth && duration.IsEnabled() && prefs.glideMs == 300 && glide.Duration() == 300ms);
    duration.Value(80);
    for (int index : {1, 2, 0})
    {
        get<ComboBox>(L"Theme").SelectedIndex(index);
        check(prefs.theme == index && root.RequestedTheme() == ElementTheme(index));
        HIGHCONTRASTW contrast{sizeof(contrast)};
        SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
        if (index && !(contrast.dwFlags & HCF_HIGHCONTRASTON))
        {
            auto key = index == 1 ? L"Light" : L"Dark";
            auto colors = root.Resources().ThemeDictionaries().Lookup(box_value(key)).as<ResourceDictionary>();
            check(dim == colors.Lookup(box_value(L"Pending")).as<Media::Brush>());
            check(good == colors.Lookup(box_value(L"Correct")).as<Media::Brush>());
            check(bad == colors.Lookup(box_value(L"Wrong")).as<Media::Brush>());
        }
    }
    get<Slider>(L"Level").Value(47);
    get<ComboBox>(L"Pack").SelectedIndex(3);
    check(prefs.volume == 47 && prefs.pack == 3 && label(L"Volume") == L"47%");
    get<ComboBox>(L"Pack").SelectedIndex(0);
    check(!get<Slider>(L"Level").IsEnabled() && label(L"Volume") == L"Off");
    get<ComboBox>(L"Pack").SelectedIndex(3);
    check(get<Slider>(L"Level").IsEnabled() && label(L"Volume") == L"47%");
    press(Key::Escape, t);
    check(only(Typing) && bar(L"Options") && !session.test.cursor());
    about();
    check(get<HyperlinkButton>(L"Author").NavigateUri().AbsoluteUri() == L"https://github.com/bharathajjarapu");
    for (float width : {344.f, 560.f, 1200.f})
    {
        arrange(width);
        auto logo = titleRect(L"Logo", 1), author = titleRect(L"Author", 1);
        auto credit = titleRect(L"Credit", 1);
        check(credit.X > 0 && credit.X + credit.Width <= width && credit.Y + credit.Height <= root.ActualHeight());
        check(shown(L"Back") && logo.Height == 64 && logo.Y >= 40);
        check(logo.Y + logo.Height < author.Y && author.Y + author.Height <= root.ActualHeight());
    }
    check(only(About) && bar(nullptr) && get<Image>(L"Logo").Source());
    press(Key::Escape, t);

    arrange(700);
    get<ComboBox>(L"Time").SelectedIndex(0);
    check(session.limit == 15 && label(L"Clock") == L"15");
    // Compare targets with WinUI's laid-out insertion points, including wraps in both directions.
    auto checkCaret = [&] {
        root.Measure({700, 450});
        root.Arrange({0, 0, 700, 450});
        auto& test = session.test;
        auto run = display.Inlines().GetAt(test.cursor() - test.first());
        auto bounds = run.ContentStart().GetCharacterRect(Documents::LogicalDirection::Forward);
        auto target = caretTarget();
        check(std::abs(target.x - bounds.X) < .5f && std::abs(target.y - caretTop - bounds.Y) < .5f);
    };
    checkCaret();
    for (int i = 0; i < 300; ++i)
    {
        if (i % 10 == 0) tick(t + i * .04);
        input(session.test.text[i], t + i * .04);
        check(display.Inlines().GetAt(i - session.test.first()).Foreground() == good);
        checkCaret();
    }
    // Resize a running test. Compare the rendered passage and insertion point in window coordinates.
    auto typed = session.test.text.substr(0, session.test.cursor());
    auto checkPassage = [&](float width, float height) {
        arrange(width, height);
        auto& test = session.test;
        auto page = titleRect(L"Page", 1);
        auto hint = titleRect(L"Hint", 1);
        int header = width < 540 ? 80 : 40;
        check(page.Width >= width * .84 && page.X >= 15 && page.X + page.Width <= width - 15);
        double above = page.Y - header, below = height - hint.Y - hint.Height;
        check(above >= 0 && below >= 0 && std::abs(above - below) <= 2);
        double space = height - header - 48;
        check(page.Height >= space * .4 && page.Height <= space * .8);
        check(hint.Y >= page.Y + page.Height - 1 && hint.Y + hint.Height <= height);
        check(test.cursor() == 300 && test.text.starts_with(typed) && test.accuracy() == 100 && session.running);
        check(test.row() >= 0 && test.row() < test.visibleLines() - 1);
        auto run = display.Inlines().GetAt(test.cursor() - test.first());
        auto bounds = run.ContentStart().GetCharacterRect(Documents::LogicalDirection::Forward);
        auto target = caretTarget();
        auto transform = display.TransformToVisual(root);
        auto glyph = transform.TransformPoint({bounds.X, bounds.Y + caretTop});
        auto point = transform.TransformPoint({target.x, target.y});
        check(std::abs(point.X - glyph.X) < 1 && std::abs(point.Y - glyph.Y) < 1);
        check(point.X >= page.X && point.X < page.X + page.Width && point.Y < hint.Y);
    };
    checkPassage(1074 / 1.25f, 664 / 1.25f);
    check(session.test.visibleLines() == 5);
    checkPassage(1074, 664);
    checkPassage(360, 900);
    checkPassage(3440, 480);
    for (float scale : {1.f, 1.25f, 1.5f, 1.75f, 2.f, 2.5f})
        checkPassage(3840 / scale, 2160 / scale);
    checkPassage(560, 288);
    checkPassage(700, 450);
    for (int i = 0; i < 200; ++i)
    {
        press(Key::Back, t + 12);
        checkCaret();
    }
    check(session.test.cursor() == 100 && session.test.first() <= 100 && label(L"Clock") == L"4");
    check(press(Key::Tab, t + 13) && shown(L"ConfirmHint"));
    check(tick(t + session.limit) && only(Results) && bar(L"Options"));
    check(!confirming && shown(L"TabHint") && !shown(L"ConfirmHint"));
    check(!input(L'a', t + session.limit));
    check(label(L"Speed") == L"80" && label(L"Accuracy") == L"100%" && shown(L"Star"));
    check(label(L"Record") == L"80" && label(L"Final") == L"Final 80 WPM");
    auto verifyResults = [&](float width, float height) {
        auto measure = [&] {
            root.Measure({width, height});
            root.Arrange({0, 0, width, height});
        };
        measure();
        layout();
        measure();
        sizeResults();
        measure();
        plot();
        measure();
        auto chart = titleRect(L"Chart", 1);
        auto speed = titleRect(L"Speed", 1), accuracy = titleRect(L"Accuracy", 1),
             record = titleRect(L"Record", 1);
        auto button = titleRect(L"ContinueAction", 1);
        check(speed.X < accuracy.X && accuracy.X < record.X && record.X + record.Width <= width);
        check(speed.Y + speed.Height < chart.Y && chart.Y + chart.Height < button.Y);
        check(button.Y + button.Height <= height && button.X + button.Width <= width);
        check(chart.Width > width * .64 && chart.Height >= 58 && chart.X + chart.Width < width);
        if (height > 600) check(chart.Height > height * .48);
        auto legend = titleRect(L"Legend", 1);
        if (Grid::GetRow(get(L"Legend")) == 0)
        {
            check(legend.X + legend.Width < titleRect(L"Peak", 1).X);
            if (shown(L"ChartTitle"))
            {
                auto title = titleRect(L"ChartTitle", 1);
                check(title.X + get<TextBlock>(L"ChartTitle").DesiredSize().Width < legend.X);
            }
        }
        auto points = get<Shapes::Polyline>(L"Line").Points();
        check(std::abs(points.GetAt(points.Size() - 1).X - get(L"Chart").ActualWidth()) < .1);
        auto ticks = get<Canvas>(L"Times").Children();
        check(ticks.Size() >= 2 && ticks.GetAt(0).as<TextBlock>().Text() == L"5s");
        check(ticks.GetAt(ticks.Size() - 1).as<TextBlock>().Text() == to_hstring(session.limit) + L"s");
        for (unsigned i = 1; i < ticks.Size(); ++i)
            check(Canvas::GetLeft(ticks.GetAt(i)) - Canvas::GetLeft(ticks.GetAt(i - 1)) >= 36);
    };
    for (float width : {344.f, 360.f, 420.f, 540.f, 560.f, 700.f, 1200.f})
        verifyResults(width, CompactHeight + (width < 540 ? 40.f : 0.f));
    for (float scale : {1.f, 1.25f, 1.5f, 1.75f, 2.f, 2.5f})
    {
        verifyResults(1366 / scale, 768 / scale + (1366 / scale < 540 ? 40.f : 0.f));
        verifyResults(1920 / scale, 1080 / scale);
        verifyResults(3840 / scale, 2160 / scale);
    }
    verifyResults(360, 900);
    verifyResults(3440, 480);
    verifyResults(560, 288);
    inspect(0, 400);
    check(label(L"Reading").starts_with(L"5 s"));
    inspect(400, 400);
    check(label(L"Reading").starts_with(L"15 s"));
    visible(L"Tip", false);
    check(get<Shapes::Polyline>(L"Line").Points().Size() == 21 &&
          get<Shapes::Polygon>(L"Area").Points().Size() == 23);
    // An opening sprint followed by no typing has an all-zero curve and a nonzero final score.
    for (int limit : {30, 60})
    {
        session.limit = limit;
        session.samples.assign(2 * (limit - 5) + 1, 0);
        session.record = false;
        finish();
        verifyResults(344, 328);
        verifyResults(1920, 1080);
        check(get<Shapes::Line>(L"Average").Y1() >= 0 && label(L"Peak") == L"3 s peak \u00b7 0");
    }
    check(!press(Key::Enter, t) && only(Results));
    press(Key::Tab, t);
    arrange(560);
    for (float width : {344.f, 420.f, 480.f, 560.f, 1200.f})
    {
        arrange(width);
        sizeResults();
        arrange(width);
        auto keys = titleRect(L"RestartPrompt", 1), button = titleRect(L"RepeatButton", 1);
        check(bar(L"Options") && shown(L"RestartPrompt") && !shown(L"Warmup"));
        check(keys.Width > 150 && keys.X <= 32 && keys.Y + keys.Height <= root.ActualHeight());
        check(keys.Y >= button.Y + button.Height || keys.X + keys.Width < button.X);
    }
    press(Key::Escape, t);
    check(only(Results) && bar(L"Options") && !shown(L"RestartPrompt") && shown(L"Warmup"));
    press(Key::Tab, t);
    press(Key::Enter, t);
    check(only(Typing) && !session.test.cursor());
    get<ComboBox>(L"Time").SelectedIndex(3);
    check(session.words == 10 && label(L"Clock") == L"1 / 10");
    auto passage = session.test.text;
    for (double duration : {3., 5., 8.75})
    {
        arrange(344);
        reset(true);
        check(session.test.text == passage && !session.test.cursor());
        for (size_t i = 0; i < passage.size(); ++i)
        {
            check(only(Typing));
            input(passage[i], duration * i / (passage.size() - 1));
        }
        arrange(344);
        check(only(Results) && label(L"Accuracy") == L"100%" && shown(L"Panel") == (duration >= 5.5));
        check(shown(L"Summary") == (duration < 5.5) && label(L"Record") == to_hstring(passage.size() * 4));
        auto button = titleRect(L"RepeatButton", 1);
        check(button.X > 0 && button.X + button.Width < titleRect(L"ContinueAction", 1).X);
    }
    inspect(400, 400);
    check(label(L"Reading").starts_with(L"8.5 s"));
    get<ComboBox>(L"Time").SelectedIndex(6);
    check(session.words == 100 && !prefs.best());
    arrange(700, 450);
    for (int i = 0; i < 100; ++i)
        input(session.test.text[i], i * .1);
    checkCaret();
    check(label(L"Clock") == to_hstring(session.test.word()) + L" / 100");
}

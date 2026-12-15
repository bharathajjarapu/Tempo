#include "session.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool condition, const char* message)
{
    if (condition) return;
    std::printf("FAILED: %s\n", message);
    std::exit(1);
}

int main()
{
    for (auto mode : {TextMode::Simple, TextMode::Punctuation, TextMode::Numbers})
    {
        // The width comes from the rendered font and can change with display scaling.
        for (int width : {32, 44, 45, 46, 55})
        {
            Preferences prefs;
            prefs.mode = int(mode);
            Session run(prefs, width);
            auto& page = run.test;
            for (int i = 0; i < 500; ++i)
            {
                if (page.column() == 0)
                {
                    for (int row = 0; row < page.visibleLines(); ++row)
                    {
                        int begin = page.lineStart(row);
                        int end = row + 1 < page.visibleLines() ? page.lineStart(row + 1) : page.end();
                        check(end > begin && end - begin <= width + 1 && page.endsLine(end - 1),
                              "Incorrect line break");
                        check(page.text.find(L' ', end) > size_t(begin + width), "Premature wrap");
                    }
                }
                page.type(page.text[i]);
            }
        }
        TypingTest test(mode, 45);
        for (int i = 0; i < 3000; i++)
        {
            int first = test.first();
            check(test.type(test.text[i]), "Matching input rejected");
            if (test.first() != first)
                check(test.row() == test.visibleLines() - 2 && test.column() == 0, "Scroll moved typing row");
            check(test.row() >= 0 && test.row() < test.visibleLines() && test.column() <= 45,
                  "Caret out of range");
        }
        auto passage = test.text.substr(0, test.cursor());
        for (auto [width, rows] : {std::pair{24, 5}, {24, 17}, {65, 9}, {410, 12}, {45, 5}})
        {
            check(test.resize(width, rows) && !test.resize(width, rows), "Unnecessary layout update");
            check(test.cursor() == 3000 && test.accuracy() == 100 && test.text.starts_with(passage),
                  "Resize lost input");
            check(test.column() <= width && test.first() <= test.cursor() && test.cursor() < test.end(),
                  "Resize lost caret");
        }
        for (int i = 3000; i > 0; i--)
        {
            int first = test.first();
            test.backspace();
            if (test.first() != first)
                check(test.row() == 0 && test.endsLine(test.cursor()), "Backspace skipped a line");
            check(test.cursor() == i - 1, "Backspace left stale input");
            check(test.first() <= test.cursor() && test.cursor() < test.end(), "Backspace scrolled off screen");
        }
        test.backspace();
        check(test.cursor() == 0 && test.wpm(30) == 0, "Empty test");
        test = TypingTest(mode, 45);
        for (int i = 0; i < 4; i++)
            test.type(test.text[i]);
        check(!test.type(L'#') && test.accuracy() == 80, "Incorrect input");
        test.backspace();
        check(test.accuracy() == 80 && test.wpm(15) == 3, "Partial word or correction");
    }
    for (int duration = 0; duration < 3; ++duration)
    {
        Preferences prefs;
        prefs.duration = duration;
        Session run(prefs);
        run.resume(10);
        for (int i = 0; i < 100; ++i)
            run.test.type(run.test.text[i]);
        run.pause(12);
        check(run.seconds(100) == 2 && !run.tick(100, prefs), "Pause charged elapsed time");
        run.resume(100);
        check(!run.tick(100 + run.limit - 2.1, prefs), "Ended too early");
        check(run.tick(100 + run.limit - 2, prefs), "Missed deadline");
        check(run.record && prefs.best() == 1200 / run.limit, "Personal best");
        check(run.samples.size() == size_t(2 * (run.limit - 5) + 1), "Graph duration");
        check(*std::max_element(run.samples.begin(), run.samples.end()) == 0, "Opening sprint counted");

        Session steady(prefs);
        steady.resume(0);
        for (int i = 0; i < run.limit * 5; ++i)
        {
            check(!steady.tick(i / 5., prefs), "Early finish");
            steady.test.type(steady.test.text[i]);
        }
        check(steady.tick(run.limit + .3, prefs) && steady.rate() == 60, "Five characters per second");
        for (int speed : steady.samples)
            check(speed == 60, "Rolling speed changed during steady typing");
    }
    Preferences prefs;
    Session sprint(prefs);
    sprint.resume(0);
    for (int i = 0; i < 40; ++i)
        sprint.test.type(sprint.test.text[i]);
    sprint.tick(2, prefs);
    for (int i = 0; i < 18; ++i)
        sprint.test.type(sprint.test.text[sprint.test.cursor()]);
    sprint.tick(5, prefs);
    for (int i = 0; i < 20; ++i)
        sprint.test.backspace();
    sprint.tick(30, prefs);
    check(sprint.samples.front() == 72 && sprint.samples.back() == 0, "First complete window or idle tail");
    check(*std::min_element(sprint.samples.begin(), sprint.samples.end()) == 0, "Negative rolling speed");
    check(sprint.rate() == 15 && prefs.best() == 15, "Peak affected final WPM");
    // Replay the 30-second fast-start example from the results preview.
    Session example(prefs);
    example.resume(0);
    const int keys[] = {7, 6, 5, 5, 3, 3, 3, 3, 3, 3, 3, 2, 2, 2, 2, 2, 3, 3, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 1, 2,
                        2, 2, 2, 3, 3, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 2, 2, 2, 2, 2, 3, 3, 4, 4, 4, 3, 3, 3, 3};
    for (int i = 0; i < 60; ++i)
    {
        example.tick(i * .5, prefs);
        if (i % 10 == 5)
        {
            example.test.type(L'#');
            example.test.backspace();
        }
        for (int j = 0; j < keys[i]; ++j)
            example.test.type(example.test.text[example.test.cursor()]);
    }
    example.tick(30, prefs);
    check(example.test.retained() == 185 && example.rate() == 74, "Example WPM");
    check(example.test.accuracy() == 18500. / 191, "Corrected errors lost");
    check(*std::max_element(example.samples.begin(), example.samples.end()) == 88, "Example peak");
    static_assert(std::size(Words) == 1000);
    Preferences scores;
    for (int m = 0; m < 3; ++m)
    {
        scores.mode = m;
        for (int d = 0; d < 7; ++d)
        {
            scores.duration = d;
            check(!scores.best(), "Shared record");
            Session run(scores, 12, 3);
            Session repeat(scores, 77, 7, run.seed);
            auto& test = run.test;
            if (run.words)
                check(std::count(test.text.begin(), test.text.end(), L' ') + 1 == run.words, "Word count");
            if (m == int(TextMode::Numbers))
                check(test.text.find_first_of(L"0123456789") != std::wstring::npos, "No numbers in Numbers mode");
            int length = run.words ? int(test.text.size()) : 1200;
            run.resume(0);
            run.pause(1);
            run.resume(51);
            for (int i = 0; i < length; ++i)
            {
                if (i % 41 == 0) test.resize(i % 2 ? 12 : 55, 3);
                check(test.first() <= i && i < test.end() && !test.complete(), "Cursor outside passage");
                check(test.text[i] == repeat.test.text[i], "Retry changed passage");
                auto c = test.text[i];
                int word = test.word();
                test.type(c);
                if (c == L' ')
                {
                    test.backspace();
                    check(test.word() == word, "Backspace progress");
                    test.type(c);
                }
                repeat.test.type(c);
            }
            check(test.complete() == bool(run.words), "Incorrect completion");
            if (run.words)
            {
                test.resize(12, 3);
                while (test.cursor())
                    test.backspace();
                for (auto c : test.text)
                {
                    check(test.cursor() < test.end(), "Retyping scrolled beyond last visible row");
                    test.type(c);
                }
            }
            if (run.words) check(test.word() == run.words && !test.type(L' '), "Last character");
            double seconds = run.words ? 12 : run.limit;
            check(run.tick(50 + seconds, scores) && run.record && scores.best() == int(length * 12 / seconds),
                  "Record or active time");
            repeat.resume(0);
            check(repeat.tick(seconds + 1, scores) && !repeat.record && scores.best() == run.rate(),
                  "Lost record");
        }
    }
    std::puts("All typing checks passed.");
}

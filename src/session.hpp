#pragma once
#include "typing.hpp"

inline constexpr int Durations[] = {15, 30, 60};
inline constexpr int Goals[] = {10, 25, 50, 100};

struct Preferences
{
    int duration = 1, mode = 0, pack = 1, volume = 60, theme = 0;
    bool smooth = true;
    static constexpr int defaultGlide = 80;
    int glideMs = defaultGlide;
    int records[3][7]{};
    int limit() const { return duration < 3 ? Durations[duration] : 0; }
    int words() const { return duration < 3 ? 0 : Goals[duration - 3]; }
    int& best() { return records[mode][duration]; }
};

// Time is injected in seconds so keyboard, timer and focus events share one deadline.
struct Session
{
    TypingTest test;
    unsigned seed;
    int limit, words;
    bool running = false, finished = false, record = false;
    double elapsed = 0, started = 0;
    static constexpr int warmup = 2, window = 3;
    std::vector<int> samples;
    std::vector<int> counts;

    explicit Session(const Preferences& p, int columns = 45, int rows = 5, unsigned seed = newSeed())
        : test(TextMode(p.mode), columns, rows, p.words(), seed), seed(seed), limit(p.limit()), words(p.words())
    {
        counts.reserve(limit * 2);
    }
    double seconds(double now) const { return elapsed + (running ? now - started : 0); }
    int rate() const { return test.wpm(words ? elapsed : limit); }
    void resume(double now)
    {
        if (finished || running) return;
        started = now;
        running = true;
    }
    void pause(double now)
    {
        elapsed = seconds(now);
        running = false;
    }
    bool tick(double now, Preferences& prefs)
    {
        if (!running) return false;
        const double t = seconds(now);
        // Called before each edit as well as on timer ticks. Delayed ticks cannot
        // assign a later keystroke to an earlier half-second boundary.
        while ((counts.size() + 1) * .5 <= (words ? t : std::min(t, double(limit))))
            counts.push_back(test.retained());
        if (words ? !test.complete() : t < limit) return false;
        pause(now);
        if (!words) elapsed = limit;
        finished = true;
        // The first window covers [2s, 5s). Deletions can cancel progress.
        for (size_t end = (warmup + window) * 2 - 1; end < counts.size(); ++end)
        {
            int gain = counts[end] - counts[end - window * 2];
            samples.push_back(std::max(0, gain) * 12 / window);
        }
        record = rate() > prefs.best();
        if (record) prefs.best() = rate();
        return true;
    }
};

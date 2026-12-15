#pragma once
#include "words.hpp"
#include <algorithm>
#include <cwctype>
#include <random>
#include <string>
#include <vector>

enum class TextMode
{
    Simple,
    Punctuation,
    Numbers
};

inline unsigned newSeed()
{
    static std::mt19937 source{std::random_device{}()};
    return source();
}

inline std::wstring generateWords(int count, TextMode mode, std::minstd_rand& random)
{
    auto next = [&](int low, int high) { return std::uniform_int_distribution<int>(low, high)(random); };
    std::wstring text;
    bool capital = mode == TextMode::Punctuation;
    int number = mode == TextMode::Numbers ? next(0, count - 1) : -1;
    for (int i = 0; i < count; i++)
    {
        std::wstring word = Words[next(0, int(std::size(Words)) - 1)];
        if (mode == TextMode::Numbers && (i == number || next(0, 99) < 12))
            word = std::to_wstring(next(1, 999));
        else if (mode == TextMode::Punctuation)
        {
            if (capital) word[0] = wchar_t(std::towupper(word[0]));
            capital = false;
            if (i == count - 1)
                word += L'.';
            else if (next(0, 99) < 25)
            {
                int roll = next(0, 9);
                word += roll < 5 ? L',' : roll < 7 ? L'.' : roll < 8 ? L'!' : roll < 9 ? L'?' : L';';
                capital = roll >= 5 && roll < 9;
            }
        }
        if (i) text += L' ';
        text += word;
    }
    return text;
}

class TypingTest
{
    TextMode mode;
    std::minstd_rand random;
    int goal, spaces = 0;
    int columns, rows;
    std::vector<int> lines{0};
    std::vector<bool> hits;
    int correct = 0, line = 0, top = 0;
    int attempts = 0, errors = 0;

    void fill()
    {
        // Only index complete lines so appending words never changes a visible break.
        while (int(lines.size()) <= top + rows)
        {
            if (goal && int(text.size()) - lines.back() <= columns)
            {
                // A virtual break lets the last word finish without a trailing space.
                if (lines.back() <= int(text.size())) lines.push_back(int(text.size()) + 1);
                break;
            }
            while (int(text.size()) - lines.back() <= columns)
                text += (text.empty() ? L"" : L" ") + generateWords(80, mode, random);
            lines.push_back(int(text.rfind(L' ', lines.back() + columns)) + 1);
        }
    }

    void nextLine()
    {
        ++line;
        if (row() == rows - 1 && lines[line + 1] <= int(text.size()))
        {
            ++top;
            fill();
        }
    }

  public:
    std::wstring text;

    TypingTest(TextMode mode, int columns, int rows = 5, int words = 0, unsigned seed = newSeed())
        : mode(mode), random(seed), goal(words), columns(std::max(12, columns)), rows(std::max(3, rows))
    {
        if (goal) text = generateWords(goal, mode, random);
        fill();
    }

    bool complete() const { return goal && cursor() == int(text.size()); }
    int word() const { return spaces + 1; }
    int visibleLines() const { return std::min(rows, int(lines.size()) - 1 - top); }

    // Rewrap the same passage and keep the user's input and score.
    bool resize(int width, int height)
    {
        width = std::max(12, width);
        height = std::max(3, height);
        if (columns == width && rows == height) return false;
        rows = height;
        columns = width;
        lines.resize(1);
        line = top = 0;
        fill();
        while (cursor() >= lines[line + 1])
            nextLine();
        return true;
    }

    int cursor() const { return int(hits.size()); }
    int lineStart(int row) const { return lines[top + row]; }
    int first() const { return lines[top]; }
    bool endsLine(int i) const { return text[i] == L' ' && std::binary_search(lines.begin(), lines.end(), i + 1); }
    int end() const { return std::min(int(text.size()), lineStart(visibleLines())); }
    int row() const { return line - top; }
    int column() const { return cursor() - lines[line]; }
    int retained() const { return correct; }
    double accuracy() const { return attempts ? 100.0 * (attempts - errors) / attempts : 0; }
    int wpm(double seconds) const { return seconds > 0 ? int(correct * 12.0 / seconds) : 0; }
    bool hit(int index) const { return hits[index]; }

    bool type(wchar_t character)
    {
        if (complete()) return false;
        spaces += text[cursor()] == L' ';
        bool match = character == text[cursor()];
        ++attempts;
        if (!match) ++errors;
        hits.push_back(match);
        correct += match;
        if (cursor() == lines[line + 1]) nextLine();
        return match;
    }

    void backspace()
    {
        if (hits.empty()) return;
        correct -= hits.back();
        hits.pop_back();
        spaces -= text[cursor()] == L' ';
        if (cursor() < lines[line]) line--;
        if (line < top) top = line;
    }
};

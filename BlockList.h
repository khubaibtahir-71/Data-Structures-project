#pragma once

#include <iostream>
#include <cmath>
#include <string>
using namespace std;

class CountingBloomFilter {
private:
    int counterCount;
    int hashCount;
    unsigned char* counters;

public:
    CountingBloomFilter(int m = 1024, int k = 3) {
        counterCount = m;
        hashCount = k;
        counters = new unsigned char[counterCount];

        for (int i = 0; i < counterCount; i++)
            counters[i] = 0;
    }

    ~CountingBloomFilter() {
        delete[] counters;
    }

    bool mightContain(const string& word) {
        unsigned long long h1 = bloomH1(word);
        unsigned long long h2 = bloomH2(word) | 1ULL;

        for (int i = 0; i < hashCount; i++) {
            unsigned long long position =
                (h1 + (unsigned long long)i * h2) % counterCount;
            if (counters[position] == 0)
                return false;
        }
        return true;
    }

    void add(const string& word) {
        unsigned long long h1 = bloomH1(word);
        unsigned long long h2 = bloomH2(word) | 1ULL;

        for (int i = 0; i < hashCount; i++) {
            unsigned long long position =
                (h1 + (unsigned long long)i * h2) % counterCount;
            if (counters[position] < 15)
                counters[position]++;
        }
    }

    void remove(const string& word) {
        unsigned long long h1 = bloomH1(word);
        unsigned long long h2 = bloomH2(word) | 1ULL;

        for (int i = 0; i < hashCount; i++) {
            unsigned long long position =
                (h1 + (unsigned long long)i * h2) % counterCount;
            if (counters[position] < 15 && counters[position] > 0)
                counters[position]--;
        }
    }

    int saturatedCounters() {
        int total = 0;
        for (int i = 0; i < counterCount; i++)
            if (counters[i] == 15) total++;
        return total;
    }

    bool checkInvariants() {
        for (int i = 0; i < counterCount; i++)
            if (counters[i] > 15)
                return false;
        return true;
    }
};

class BlocklistData {
public:
    CountingBloomFilter filter;
    HashMap<string, bool> exactWords;
    DynArray<string> words;
    long long avoidedLookups;

    BlocklistData() {
        avoidedLookups = 0;
    }

    bool isBlocked(const string& word, bool countAvoided) {
        if (!filter.mightContain(word)) {
            if (countAvoided) avoidedLookups++;
            return false;
        }
        return exactWords.contains(word);
    }

    void addWord(const string& word) {
        exactWords.put(word, true);
        words.push(word);
        filter.add(word);
    }

    bool removeWord(const string& word) {
        if (!exactWords.remove(word))
            return false;

        filter.remove(word);

        for (int i = 0; i < words.size(); i++) {
            if (words.get(i) == word) {
                for (int j = i; j + 1 < words.size(); j++)
                    words.get(j) = words.get(j + 1);
                words.pop();
                break;
            }
        }
        return true;
    }
    bool checkInvariants() {
        if (!filter.checkInvariants() ||
            words.size() != exactWords.size())
            return false;

        for (int i = 0; i < words.size(); i++) {
            if (!exactWords.contains(words.get(i)) ||
                !filter.mightContain(words.get(i)))
                return false;

            for (int j = i + 1; j < words.size(); j++)
                if (words.get(i) == words.get(j))
                    return false;
        }

        return true;
    }

};

inline BlocklistData*& blocklistPointer() {
    static BlocklistData* data = nullptr;
    return data;
}

inline BlocklistData& blocklist() {
    if (blocklistPointer() == nullptr)
        blocklistPointer() = new BlocklistData();
    return *blocklistPointer();
}

inline void clearBlocklist() {
    delete blocklistPointer();
    blocklistPointer() = nullptr;
}

inline bool normaliseBlockWord(const string& input, string& output) {
    if (input.empty()) return false;

    output = input;
    for (int i = 0; i < (int)output.size(); i++) {
        char c = output[i];

        if (c >= 'A' && c <= 'Z')
            output[i] = c + ('a' - 'A');
        else if (!((c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9')))
            return false;
    }
    return true;
}

inline bool handleBlocklistCommand(const string& command,
    DynArray<Word>& words) {
    if (command == "block") {
        string word;
        if (!normaliseBlockWord(words.get(1).wordtext, word)) {
            cout << "error: a blocked word may contain only letters and digits"
                << endl;
            return true;
        }

        if (blocklist().exactWords.contains(word)) {
            cout << "error: " << word << " is already blocked" << endl;
            return true;
        }

        blocklist().addWord(word);
        cout << "blocked " << word << endl;
        return true;
    }

    if (command == "unblock") {
        string word;
        if (!normaliseBlockWord(words.get(1).wordtext, word)) {
            cout << "error: a blocked word may contain only letters and digits"
                << endl;
            return true;
        }

        if (!blocklist().removeWord(word)) {
            cout << "error: " << word << " is not blocked" << endl;
            return true;
        }

        cout << "unblocked " << word << endl;
        return true;
    }

    if (command == "blocked") {
        DynArray<string> sortedWords;
        for (int i = 0; i < blocklist().words.size(); i++)
            sortedWords.push(blocklist().words.get(i));

        stableSort(sortedWords, [](const string& a, const string& b) {
            return a < b;
            });

        for (int i = 0; i < sortedWords.size(); i++) {
            if (i > 0) cout << " ";
            cout << sortedWords.get(i);
        }
        if (!sortedWords.isEmpty()) cout << " ";
        cout << "exact lookups avoided so far: "
            << blocklist().avoidedLookups << endl;
        return true;
    }

    return false;
}

inline void warnBlockedWords(const string& text, int lineNumber) {
    int position = 0;
    string token;

    while (nextToken(text, position, token)) {
        if (blocklist().isBlocked(token, true)) {
            cout << "warning: line " << lineNumber
                << " contains blocked word \"" << token << "\"" << endl;
        }
    }
}

inline int countBlockedLines(ExplorerNode* file) {
    if (file == nullptr || file->document == nullptr) return 0;

    int total = 0;
    for (int i = 1; i <= file->document->text.size(); i++) {
        LineAVL::Node* line = file->document->text.select(i);
        int position = 0;
        string token;
        bool blockedLine = false;

        while (nextToken(line->text, position, token)) {
            if (blocklist().isBlocked(token, false)) {
                blockedLine = true;
                break;
            }
        }

        if (blockedLine) total++;
    }
    return total;
}

inline bool handleCountingFptest(const string& command,
    DynArray<Word>& words) {
    if (command != "fptest" ||
        words.get(1).wordtext != "counting")
        return false;

    int m = 0;
    int k = 0;
    int n = 0;

    if (!convertToNumber(words.get(2).wordtext, m) ||
        !convertToNumber(words.get(3).wordtext, k) ||
        !convertToNumber(words.get(4).wordtext, n) ||
        m < 1 || k < 1 || n < 0) {
        cout << "error: usage: fptest counting <m> <k> <n>" << endl;
        return true;
    }

    CountingBloomFilter filter(m, k);
    for (int i = 0; i < n; i++)
        filter.add("w" + to_string((long long)i));

    int falsePositives = 0;
    for (int i = 0; i < 10000; i++)
        if (filter.mightContain("x" + to_string((long long)i)))
            falsePositives++;

    double measured = (double)falsePositives / 10000.0;
    double formula = pow(1.0 - exp(-(double)k * n / m), k);

    cout << "fptest counting m=" << m << " k=" << k
        << " n=" << n << endl;
    cout << "formula: " << (int)(formula * 10000 + 0.5) / 100.0
        << "% (1-e^(-kn/m))^k" << endl;
    cout << "measured: " << (int)(measured * 10000 + 0.5) / 100.0
        << "% (" << falsePositives
        << " of 10000 queries answered \"probably present\")" << endl;
    cout << "saturated counters: "
        << filter.saturatedCounters() << endl;
    return true;
}
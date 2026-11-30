#pragma once

#include <iostream>
#include <string>
#include <cmath>
#include "DynArray.h"
using namespace std;

// A plain Bloom filter: m bits, k positions per word (double hashing).
class BloomFilter {
private:
    unsigned char* bytes;
    unsigned long long bitCount;
    int hashCount;

public:
    BloomFilter(unsigned long long m, int k) {
        if (m == 0)
            m = 1;

        bitCount = m;
        hashCount = k;

        unsigned long long byteCount = (m + 7) / 8;
        bytes = new unsigned char[byteCount];

        for (unsigned long long i = 0; i < byteCount; i++)
            bytes[i] = 0;
    }

    // Exact copy (a new commit starts from a copy of its parent's filter).
    BloomFilter(const BloomFilter& other) {
        bitCount = other.bitCount;
        hashCount = other.hashCount;

        unsigned long long byteCount = (bitCount + 7) / 8;
        bytes = new unsigned char[byteCount];

        for (unsigned long long i = 0; i < byteCount; i++)
            bytes[i] = other.bytes[i];
    }

    BloomFilter& operator=(const BloomFilter&) = delete;

    ~BloomFilter() {
        delete[] bytes;
    }

    unsigned long long bits() const {
        return bitCount;
    }

    int hashes() const {
        return hashCount;
    }

    void add(const string& word) {
        unsigned long long h1 = bloomH1(word);
        unsigned long long h2 = bloomH2(word);

        for (int i = 0; i < hashCount; i++) {
            unsigned long long p = bloomPosition(h1, h2, i, bitCount);
            bytes[p / 8] = bytes[p / 8] | (unsigned char)(1 << (p % 8));
        }
    }

    // False means "definitely not added". True means "maybe added".
    bool mightContain(const string& word) const {
        unsigned long long h1 = bloomH1(word);
        unsigned long long h2 = bloomH2(word);

        for (int i = 0; i < hashCount; i++) {
            unsigned long long p = bloomPosition(h1, h2, i, bitCount);

            if ((bytes[p / 8] & (1 << (p % 8))) == 0)
                return false;
        }

        return true;
    }

    // Bitwise OR with another filter of the same size (used by merge commits).
    void orWith(const BloomFilter& other) {
        unsigned long long byteCount = (bitCount + 7) / 8;

        for (unsigned long long i = 0; i < byteCount; i++)
            bytes[i] = bytes[i] | other.bytes[i];
    }
};

const unsigned long long COMMIT_FILTER_BITS = 4 * 1024 * 8; // 4 KB
const int COMMIT_FILTER_K = 3;

inline void addOperationToFilter(BloomFilter& filter, const Operation& operation) {
    if (operation.type == DELETE_LINE)
        return;

    int pos = 0;
    string word;

    while (nextToken(operation.newText, pos, word))
        filter.add(word);
}

inline BloomFilter* makeCommitFilter(const Commit* parent) {
    if (parent != nullptr && parent->bloom != nullptr)
        return new BloomFilter(*parent->bloom);

    return new BloomFilter(COMMIT_FILTER_BITS, COMMIT_FILTER_K);
}

// Filter of a merge commit: OR of both parents' filters plus the applied ops' tokens.
inline BloomFilter* makeMergeFilter(const Commit* parent1, const Commit* parent2) {
    BloomFilter* filter = makeCommitFilter(parent1);

    if (parent2 != nullptr && parent2->bloom != nullptr)
        filter->orWith(*parent2->bloom);

    return filter;
}

inline void runBloomTest(unsigned long long m, int k, int n) {
    BloomFilter filter(m, k);

    for (int i = 0; i < n; i++)
        filter.add("w" + to_string(i));

    int falsePositives = 0;
    const int QUERIES = 10000;

    for (int i = 0; i < QUERIES; i++) {
        if (filter.mightContain("x" + to_string(i)))
            falsePositives++;
    }

    double measured = (double)falsePositives / QUERIES;

    // Formula: (1 - e^(-k n / m))^k
    double formula = pow(1.0 - exp(-(double)k * n / (double)m), k);

    cout << "bloom m=" << m << " k=" << k << " n=" << n
        << " measured=" << measured << " formula=" << formula << endl;
}


struct ShingleDoc {
    unsigned long long fileID;
    DynArray<string> shingles;   
    HashMap<string, int> exactSet; 
    BloomFilter* filter;

    ShingleDoc() {
        fileID = 0;
        filter = nullptr;
    }

    ~ShingleDoc() {
        delete filter;
    }

    ShingleDoc(const ShingleDoc&) = delete;
    ShingleDoc& operator=(const ShingleDoc&) = delete;
};

inline bool buildShingleDoc(ShingleDoc& doc, unsigned long long fileID,
    DynArray<string>& lines) {
    DynArray<string> tokens;

    for (int i = 0; i < lines.size(); i++) {
        int pos = 0;
        string word;

        while (nextToken(lines.get(i), pos, word))
            tokens.push(word);
    }

    if (tokens.size() < 3)
        return false;

    doc.fileID = fileID;

    for (int i = 0; i + 2 < tokens.size(); i++) {
        string shingle = tokens.get(i) + " " + tokens.get(i + 1) + " " + tokens.get(i + 2);

        if (!doc.exactSet.contains(shingle)) {
            doc.exactSet.put(shingle, 1);
            doc.shingles.push(shingle);
        }
    }

    doc.filter = new BloomFilter((unsigned long long)doc.shingles.size() * 10, 7);

    for (int i = 0; i < doc.shingles.size(); i++)
        doc.filter->add(doc.shingles.get(i));

    return true;
}

// How many of a's shingles does b's Bloom filter report present?
inline int bloomPresent(ShingleDoc& a, ShingleDoc& b) {
    int present = 0;

    for (int i = 0; i < a.shingles.size(); i++) {
        if (b.filter->mightContain(a.shingles.get(i)))
            present++;
    }

    return present;
}

// How many of a's shingles really appear in b?
inline int exactPresent(ShingleDoc& a, ShingleDoc& b) {
    int present = 0;

    for (int i = 0; i < a.shingles.size(); i++) {
        if (b.exactSet.contains(a.shingles.get(i)))
            present++;
    }

    return present;
}

// present / total as a whole percent, halves rounded up (integers only).
inline int roundedPercent(int present, int total) {
    return (200 * present + total) / (2 * total);
}

// One entry of the top-k heap (BoundedHeap compares score, then visit).
struct SimilarPair {
    double score; 
    int visit;    
    int docA;    
    int docB;

    SimilarPair() {
        score = 0;
        visit = 0;
        docA = 0;
        docB = 0;
    }
};

inline void reportSimilar(DynArray<ShingleDoc*>& docs, int k, int percent) {
    BoundedHeap<SimilarPair> heap(k);
    int visit = 0;

    for (int a = 0; a < docs.size(); a++) {
        for (int b = a + 1; b < docs.size(); b++) {
            ShingleDoc& A = *docs.get(a);
            ShingleDoc& B = *docs.get(b);

            int presentAB = bloomPresent(A, B);
            int presentBA = bloomPresent(B, A);
            int nA = A.shingles.size();
            int nB = B.shingles.size();

            // Larger direction, compared with integers (no rounding surprises).
            bool aToB = (long long)presentAB * nB >= (long long)presentBA * nA;
            int present = aToB ? presentAB : presentBA;
            int total = aToB ? nA : nB;

            visit++;

            // Below the threshold: not a candidate.
            if ((long long)present * 100 < (long long)percent * total)
                continue;

            SimilarPair entry;
            entry.score = (double)present / total;
            entry.visit = visit;
            entry.docA = a;
            entry.docB = b;
            heap.push(entry);
        }
    }

    if (heap.size() == 0) {
        cout << "no pair of documents reaches " << percent << "% similarity" << endl;
        return;
    }

    // The heap gives the smallest first, so collect and print backwards.
    DynArray<SimilarPair> ordered;

    while (heap.size() > 0)
        ordered.push(heap.pop());

    for (int i = ordered.size() - 1; i >= 0; i--) {
        SimilarPair& pair = ordered.get(i);
        ShingleDoc& A = *docs.get(pair.docA);
        ShingleDoc& B = *docs.get(pair.docB);

        int bloomAB = bloomPresent(A, B);
        int bloomBA = bloomPresent(B, A);
        int exactAB = exactPresent(A, B);
        int exactBA = exactPresent(B, A);
        int nA = A.shingles.size();
        int nB = B.shingles.size();

        bool bloomUsesAB = (long long)bloomAB * nB >= (long long)bloomBA * nA;
        int bloomPercent = bloomUsesAB ? roundedPercent(bloomAB, nA) : roundedPercent(bloomBA, nB);

        bool exactUsesAB = (long long)exactAB * nB >= (long long)exactBA * nA;
        int exactPercent = exactUsesAB ? roundedPercent(exactAB, nA) : roundedPercent(exactBA, nB);

        // Adjust this line to your spec's output format (names, "note" column).
        cout << "F" << A.fileID << " ~ F" << B.fileID
            << "  bloom " << bloomPercent << "%  exact " << exactPercent << "%" << endl;
    }
}
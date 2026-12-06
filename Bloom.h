#pragma once
#pragma once

#include <cmath>
#include "Documents.h"

class BloomFilter {
private:
    int bitCount;
    int hashCount;
    DynArray<unsigned char> bytes;

public:
    BloomFilter(int bits = 32768, int hashes = 3) {
        bitCount = bits;
        hashCount = hashes;
        for (int i = 0; i < (bitCount + 7) / 8; i++)
            bytes.push(0);
    }

    void add(const string& word) {
        unsigned long long h1 = bloomH1(word);
        unsigned long long h2 = bloomH2(word) | 1ULL;

        for (int i = 0; i < hashCount; i++) {
            unsigned long long position =
                (h1 + (unsigned long long)i * h2) % bitCount;
            int byteIndex = (int)(position / 8);
            int bitIndex = (int)(position % 8);
            bytes.get(byteIndex) |= (unsigned char)(1 << bitIndex);
        }
    }

    bool mightContain(const string& word) {
        unsigned long long h1 = bloomH1(word);
        unsigned long long h2 = bloomH2(word) | 1ULL;

        for (int i = 0; i < hashCount; i++) {
            unsigned long long position =
                (h1 + (unsigned long long)i * h2) % bitCount;
            int byteIndex = (int)(position / 8);
            int bitIndex = (int)(position % 8);
            if ((bytes.get(byteIndex) & (1 << bitIndex)) == 0)
                return false;
        }
        return true;
    }

    void copyFrom(BloomFilter* other) {
        if (other == nullptr || bitCount != other->bitCount)
            return;
        for (int i = 0; i < bytes.size(); i++)
            bytes.get(i) = other->bytes.get(i);
    }

    void orWith(BloomFilter* other) {
        if (other == nullptr || bitCount != other->bitCount)
            return;
        for (int i = 0; i < bytes.size(); i++)
            bytes.get(i) |= other->bytes.get(i);
    }
};

inline Commit::~Commit() {
    delete bloom;
}

inline void buildCommitBloom(Commit* commit) {
    delete commit->bloom;
    commit->bloom = new BloomFilter();

    if (commit->parent1 != nullptr)
        commit->bloom->copyFrom(commit->parent1->bloom);
    if (commit->parent2 != nullptr)
        commit->bloom->orWith(commit->parent2->bloom);

    for (int i = 0; i < commit->operations.size(); i++) {
        Operation op = commit->operations.get(i);
        string text;

        if (op.type == INSERT_LINE)
            text = op.newText;
        else if (op.type == EDIT_LINE)
            text = op.newText;
        else
            continue;

        int position = 0;
        string token;
        while (nextToken(text, position, token))
            commit->bloom->add(token);
    }
}

struct SimilarityDocument {
    ExplorerNode* file;
    DynArray<string> shingles;
    HashMap<string, bool>* exact;
    BloomFilter* bloom;

    SimilarityDocument() {
        file = nullptr;
        exact = nullptr;
        bloom = nullptr;
    }
};

struct SimilarityPair {
    double score;
    double bloomPercent;
    double exactPercent;
    int visit;
    int first;
    int second;
    unsigned long long commonID;
};

inline void collectLiveDocuments(ExplorerNode* node,
    DynArray<ExplorerNode*>& files) {
    if (node == nullptr) return;
    if (!node->isFolder) files.push(node);
    for (int i = 0; i < node->children.size(); i++)
        collectLiveDocuments(node->children.get(i), files);
}

inline int roundedPercent(double value) {
    return (int)(value * 100.0 + 0.5);
}

inline double bloomContainment(SimilarityDocument& source,
    SimilarityDocument& target) {
    int found = 0;
    for (int i = 0; i < source.shingles.size(); i++)
        if (target.bloom->mightContain(source.shingles.get(i)))
            found++;
    return (double)found / source.shingles.size();
}

inline double exactContainment(SimilarityDocument& source,
    SimilarityDocument& target) {
    int found = 0;
    for (int i = 0; i < source.shingles.size(); i++)
        if (target.exact->contains(source.shingles.get(i)))
            found++;
    return (double)found / source.shingles.size();
}

inline unsigned long long commonCommitID(Commit* first, Commit* second) {
    DynArray<Commit*> a;
    DynArray<Commit*> b;
    HashMap<unsigned long long, bool> aSeen;
    HashMap<unsigned long long, bool> bSeen;
    collectCommits(first, a, aSeen);
    collectCommits(second, b, bSeen);

    Commit* best = nullptr;
    for (int i = 0; i < a.size(); i++) {
        Commit* c = a.get(i);
        if (bSeen.contains(c->commitID) &&
            (best == nullptr || c->depth > best->depth ||
                (c->depth == best->depth && c->commitID < best->commitID)))
            best = c;
    }
    return best == nullptr ? 0 : best->commitID;
}

inline bool handleSimilarityCommand(const string& command,
    DynArray<Word>& words, State& state) {
    if (command != "similar") return false;

    int limit = 0;
    int threshold = 80;

    if (!convertToNumber(words.get(1).wordtext, limit) || limit < 1 ||
        (words.size() == 3 &&
            (!convertToNumber(words.get(2).wordtext, threshold) ||
                threshold < 0 || threshold > 100))) {
        cout << "error: usage: similar <k> [percent]" << endl;
        return true;
    }

    DynArray<ExplorerNode*> files;
    collectLiveDocuments(state.explorer.getRoot(), files);
    stableSort(files, [](ExplorerNode* a, ExplorerNode* b) {
        return a->fileId < b->fileId;
        });

    DynArray<SimilarityDocument*> docs;

    for (int i = 0; i < files.size(); i++) {
        ExplorerNode* file = files.get(i);
        DynArray<string> tokens;

        for (int lineNo = 1;
            lineNo <= file->document->text.size(); lineNo++) {
            LineAVL::Node* line = file->document->text.select(lineNo);
            int position = 0;
            string token;
            while (nextToken(line->text, position, token))
                tokens.push(token);
        }

        if (tokens.size() < 3) continue;

        SimilarityDocument* doc = new SimilarityDocument;
        doc->file = file;
        doc->exact = new HashMap<string, bool>();

        for (int j = 0; j + 2 < tokens.size(); j++) {
            string shingle = tokens.get(j) + " " +
                tokens.get(j + 1) + " " + tokens.get(j + 2);

            if (!doc->exact->contains(shingle)) {
                doc->exact->put(shingle, true);
                doc->shingles.push(shingle);
            }
        }

        doc->bloom = new BloomFilter(doc->shingles.size() * 10, 7);
        for (int j = 0; j < doc->shingles.size(); j++)
            doc->bloom->add(doc->shingles.get(j));

        docs.push(doc);
    }

    BoundedHeap<SimilarityPair> best(limit);
    int visit = 0;

    for (int i = 0; i < docs.size(); i++) {
        for (int j = i + 1; j < docs.size(); j++) {
            SimilarityPair pair;

            double bloomAB = bloomContainment(*docs.get(i), *docs.get(j));
            double bloomBA = bloomContainment(*docs.get(j), *docs.get(i));
            double exactAB = exactContainment(*docs.get(i), *docs.get(j));
            double exactBA = exactContainment(*docs.get(j), *docs.get(i));

            pair.score = bloomAB > bloomBA ? bloomAB : bloomBA;
            pair.bloomPercent = pair.score;
            pair.exactPercent = exactAB > exactBA ? exactAB : exactBA;
            pair.visit = visit++;
            pair.first = i;
            pair.second = j;
            pair.commonID = commonCommitID(
                docs.get(i)->file->document->head,
                docs.get(j)->file->document->head);

            if (pair.score * 100.0 >= threshold)
                best.push(pair);
        }
    }

    if (best.size() == 0) {
        cout << "no pairs at or above " << threshold << "%" << endl;
    }
    else {
        DynArray<SimilarityPair> results;
        while (best.size() > 0)
            results.push(best.pop());

        cout << "rank A B bloom exact note" << endl;
        for (int i = results.size() - 1, rank = 1;
            i >= 0; i--, rank++) {
            SimilarityPair pair = results.get(i);
            ExplorerNode* a = docs.get(pair.first)->file;
            ExplorerNode* b = docs.get(pair.second)->file;

            cout << rank << " " << a->name << " " << b->name << " "
                << roundedPercent(pair.bloomPercent) << "% "
                << roundedPercent(pair.exactPercent) << "%";

            if (pair.commonID != 0)
                cout << " fork-related (LCA c" << pair.commonID << ")";
            cout << endl;
        }
    }

    for (int i = 0; i < docs.size(); i++) {
        delete docs.get(i)->exact;
        delete docs.get(i)->bloom;
        delete docs.get(i);
    }
    return true;
}

inline bool handleBloomTest(const string& command,
    DynArray<Word>& words) {
    if (command != "fptest") return false;

    int bitCount = 0;
    int hashes = 0;
    int amount = 0;

    if (words.get(1).wordtext != "bloom" ||
        !convertToNumber(words.get(2).wordtext, bitCount) ||
        !convertToNumber(words.get(3).wordtext, hashes) ||
        !convertToNumber(words.get(4).wordtext, amount) ||
        bitCount < 1 || hashes < 1 || amount < 0) {
        cout << "error: usage: fptest bloom <m> <k> <n>" << endl;
        return true;
    }

    BloomFilter filter(bitCount, hashes);
    for (int i = 0; i < amount; i++)
        filter.add("w" + to_string((long long)i));

    int falsePositives = 0;
    for (int i = 0; i < 10000; i++)
        if (filter.mightContain("x" + to_string((long long)i)))
            falsePositives++;

    double measured = (double)falsePositives / 10000.0;
    double formula = pow(1.0 - exp(
        -(double)hashes * amount / bitCount), hashes);

    cout << "fptest bloom m=" << bitCount
        << " k=" << hashes << " n=" << amount << endl;
    cout << "formula: " << (int)(formula * 10000 + 0.5) / 100.0
        << "% (1-e^(-kn/m))^k" << endl;
    cout << "measured: " << (int)(measured * 10000 + 0.5) / 100.0
        << "% (" << falsePositives
        << " of 10000 queries answered \"probably present\")" << endl;
    return true;
}
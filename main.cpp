#include <iostream>
#include <string>
#include <cstdlib>
#include <fstream>
#include "DynArray.h"
#include "AVL.h"
using namespace std;


long long madeCount = 0; // how many times memory was requested
long long freedCount = 0; // how many times memory was given back


void* operator new(size_t size) {
    if (size == 0) {
        size = 1;
    }
    void* p = malloc(size);
    if (p == nullptr) {
        cout << "error: out of memory" << endl;
        throw bad_alloc();
    }
    madeCount++;
    return p;
}


void operator delete(void* p) noexcept {
    if (p == nullptr)
        return;


    freedCount++;
    free(p);
}


void* operator new[](size_t size) {
    return operator new(size);
}


void operator delete[](void* p) {
    operator delete(p);
}


void operator delete(void* p, size_t) {
    operator delete(p);
}


void operator delete[](void* p, size_t) {
    operator delete(p);
}


// Prints the report. Returns true when nothing leaked.
bool trackerReport() {
    long long live = madeCount - freedCount;

    cout << "allocations: " << madeCount << " made, "
        << freedCount << " freed, " << live << " live" << endl;

    if (live != 0) {
        cout << "LEAK: " << live << " live allocations" << endl;
        return false;
    }

    return true;
}


bool isTokenChar(char c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
        return true;
    else
    {
        return false;
    }
}


char toLower(char c) {
    if (c >= 'A' && c <= 'Z')
        return c + ('a' - 'A');


    return c;
}


// Gets the next word from line, starting at position pos.
// Returns false when there are no more words.


bool nextToken(const string& line, int& pos, string& word) {
    int n = line.size();


    while (pos < n && !isTokenChar(line[pos]))
        pos++;// skip separators


    if (pos >= n)
        return false;// nothing left


    word = "";
    while (pos < n && isTokenChar(line[pos])) { // collect letters/digits
        word += toLower(line[pos]);
        pos++;
    }
    return true;
}


int countTokens(const string& line) {
    int pos = 0;
    int count = 0;
    string word;
    while (nextToken(line, pos, word)) {
        count++;
    }
    return count;
}


//hash functions
unsigned int hashInt(unsigned long long id) {
    unsigned long long product = id * 2654435761ULL;
    return product % 4294967296ULL; // keep it inside 32 bits
}


unsigned int fnv1a(const string& s) {
    unsigned int h = 2166136261U;
    for (int i = 0; i < (int)s.size(); i++) {
        h = h ^ (unsigned char)s[i];
        h = h * 16777619U;
    }
    return h;
}


unsigned int djb2(const string& s) {
    unsigned int h = 5381U;
    for (int i = 0; i < (int)s.size(); i++) {
        h = h * 33U + (unsigned char)s[i];
    }
    return h;
}


unsigned long long bloomH1(const string& word) {
    return fnv1a(word);
}


unsigned long long bloomH2(const string& word) {
    return djb2(word) | 1;
}


unsigned long long bloomPosition(unsigned long long h1, unsigned long long h2, unsigned long long i, unsigned long long m) {
    return (h1 + i * h2) % m;
}


// One name, two versions: C++ picks the right one from the key's type.
unsigned int hashKey(unsigned long long id) {
    return hashInt(id);
}


unsigned int hashKey(const string& s) {
    return fnv1a(s);
}


template <class T>
class Stack {
private:
    DynArray<T> items; // the END of this array is the top of the stack


public:
    void push(T item) {
        items.push(item);
    }


    // Remove and return the top item. Only call when the stack is not empty.
    T pop() {
        return items.pop();
    }


    // Look at the top item without removing it. Only call when not empty.
    T& top() {
        return items.get(items.size() - 1);
    }


    bool isEmpty() const {
        return items.isEmpty();
    }

    int size() const {
        return items.size();
    }
};


template <class T>
class RingQueue {
private:
    T* data; // the block of slots
    int capacity; // how many slots the block has
    int head; // slot number of the FRONT item
    int count; // how many items are in the queue


    // Double the number of slots and straighten the line out.
    void grow() {
        int newCapacity;
        if (capacity == 0) {
            newCapacity = 4;
        }


        else {
            newCapacity = capacity * 2;
        }


        T* newData = new T[newCapacity];
        for (int i = 0; i < count; i++) {
            newData[i] = data[(head + i) % capacity]; // copy front-to-back
        }
        delete[] data;
        data = newData;
        capacity = newCapacity;
        head = 0; // the line now starts at slot 0
    }


public:
    RingQueue() {
        data = nullptr;
        capacity = 0;
        head = 0;
        count = 0;
    }


    ~RingQueue() {
        delete[] data;
    }


    RingQueue(const RingQueue&) = delete;


    RingQueue& operator=(const RingQueue&) = delete;


    // Join the back of the line.
    void push(T item) {
        if (count == capacity) {
            grow();
        }


        int slot = (head + count) % capacity; // first free slot after the back
        data[slot] = item;
        count++;
    }


    // Remove and return the front item. Only call when the queue is not empty.
    T pop() {
        T item = data[head];
        head = (head + 1) % capacity;  // move the front marker, wrapping around
        count--;
        return item;
    }


    // The i-th item from the front (0 = the front). Does not remove it.
    T& get(int i) {
        return data[(head + i) % capacity];
    }


    int size() const {
        return count;
    }


    bool isEmpty() const {
        return count == 0;
    }


    // for testing / the report only
    int getCapacity() const {
        return capacity;
    }


    int getHead() const {
        return head;
    }
};


template <class K, class V>
class HashMap {
private:
    // One entry. Entries in the same drawer are linked in a chain.
    struct Node {
        K key;
        V value;
        Node* next;
        Node(const K& k, const V& v) : key(k), value(v), next(nullptr) {}
    };


    Node** buckets; // the drawers: each one points to the first entry of its chain
    int bucketCount; // how many drawers
    int count; // how many entries in total


    // Which drawer does this key belong to?
    int bucketOf(const K& key, int totalBuckets) const {
        return hashKey(key) % (unsigned int)totalBuckets;
    }


    // Put an entry at the END of a chain.
    static void appendToChain(Node** drawer, Node* node) {
        node->next = nullptr;
        if (*drawer == nullptr) {
            *drawer = node;
        }
        else {
            Node* last = *drawer;
            while (last->next != nullptr) {
                last = last->next;
            }


            last->next = node;
        }
    }


    // Double the drawers and move every entry to its new drawer.
    void rehash() {
        int newBucketCount = bucketCount * 2;
        Node** newBuckets = new Node * [newBucketCount];
        for (int i = 0; i < newBucketCount; i++) {
            newBuckets[i] = nullptr;
        }


        for (int b = 0; b < bucketCount; b++) { // old drawers in order
            Node* node = buckets[b];
            while (node != nullptr) { // chain front to back
                Node* following = node->next; // remember, appendToChain changes next
                int nb = bucketOf(node->key, newBucketCount);
                appendToChain(&newBuckets[nb], node);
                node = following;
            }
        }
        delete[] buckets;
        buckets = newBuckets;
        bucketCount = newBucketCount;
    }


public:
    HashMap() {
        bucketCount = 8;
        count = 0;
        buckets = new Node * [bucketCount];
        for (int i = 0; i < bucketCount; i++) {
            buckets[i] = nullptr;
        }
    }


    ~HashMap() {
        for (int b = 0; b < bucketCount; b++) {
            Node* node = buckets[b];
            while (node != nullptr) {
                Node* following = node->next;
                delete node;
                node = following;
            }
        }
        delete[] buckets;
    }

    void clear() {
        for (int b = 0; b < bucketCount; b++) {
            Node* node = buckets[b];
            while (node != nullptr) {
                Node* following = node->next;
                delete node;
                node = following;
            }
        }

        delete[] buckets;
        buckets = nullptr;
        bucketCount = 0;
        count = 0;
    }

    HashMap(const HashMap&) = delete;
    HashMap& operator=(const HashMap&) = delete;


    // Store a value under a key (replaces the value if the key already exists).
    void put(const K& key, const V& value) {
        int b = bucketOf(key, bucketCount);


        Node* node = buckets[b];
        while (node != nullptr) {
            if (node->key == key) {
                node->value = value; // key exists: just replace
                return;
            }
            node = node->next;
        }


        appendToChain(&buckets[b], new Node(key, value)); // new entry at the end of the chain
        count++;


        if (count * 4 > bucketCount * 3) {
            rehash();// load strictly above 0.75
        }
    }


    // Returns a pointer to the stored value, or nullptr if the key is not there.
    V* get(const K& key) {
        int b = bucketOf(key, bucketCount);
        Node* node = buckets[b];
        while (node != nullptr) {
            if (node->key == key) {
                return &node->value;
            }
            node = node->next;
        }
        return nullptr;
    }


    bool contains(const K& key) {
        return get(key) != nullptr;
    }


    // Delete an entry. Returns false if the key was not there.
    bool remove(const K& key) {
        int b = bucketOf(key, bucketCount);
        Node* previous = nullptr;
        Node* node = buckets[b];
        while (node != nullptr) {
            if (node->key == key) {
                if (previous == nullptr) {
                    buckets[b] = node->next; // it was the first in the chain
                }
                else
                    previous->next = node->next;


                delete node;
                count--;
                return true;
            }
            previous = node;
            node = node->next;
        }
        return false;
    }


    int size() const {
        return count;
    }
};


// T must have two fields:  double score;  int visit;
template <class T>
class BoundedHeap {
private:
    DynArray<T> items; // the heap, stored as an array
    int k; // how many seats the leaderboard has


    // Is a "smaller" than b? Lower score is smaller; on equal scores the LATER visit is smaller.
    bool isSmaller(const T& a, const T& b) const {
        if (a.score != b.score) {
            return a.score < b.score;
        }
        return a.visit > b.visit;
    }


    // Move the item at index i down until both children are bigger than it.
    void siftDown(int i) {
        int n = items.size();
        while (true) {
            int smallest = i;
            int left = 2 * i + 1;
            int right = 2 * i + 2;
            if (left < n && isSmaller(items.get(left), items.get(smallest))) {
                smallest = left;
            }


            if (right < n && isSmaller(items.get(right), items.get(smallest))) {
                smallest = right;
            }


            if (smallest == i) {
                return; // already in the right place
            }


            T temp = items.get(i); // swap with the smaller child
            items.get(i) = items.get(smallest);
            items.get(smallest) = temp;
            i = smallest;
        }
    }


public:
    BoundedHeap(int seats) {
        k = seats;
    }


    // Offer an entry. It is kept only if it deserves one of the k seats.
    void push(T entry) {
        if (k <= 0)
            return;


        if (items.size() < k) {
            items.push(entry);
            int i = items.size() - 1;
            while (i > 0) {
                int parent = (i - 1) / 2;
                if (!isSmaller(items.get(i), items.get(parent))) {
                    break;
                }


                T temp = items.get(i);
                items.get(i) = items.get(parent);
                items.get(parent) = temp;
                i = parent;
            }
        }
        else if (isSmaller(items.get(0), entry)) { // full: does it beat the root?
            items.get(0) = entry; // replace the root
            siftDown(0);
        }
    }


    // Remove and return the smallest entry. Only call when the heap is not empty.
    T pop() {
        T smallest = items.get(0);
        T last = items.pop();// take the last item off the array
        if (items.size() > 0) {
            items.get(0) = last;// it takes the root's place
            siftDown(0);
        }
        return smallest;
    }


    int size() const {
        return items.size();
    }


};


// Returns a negative number if a comes first, 0 if they are equal, a positive number if b comes first.
int compareNames(const string& a, const string& b) {
    int i = 0;
    while (i < (int)a.size() && i < (int)b.size()) {
        char x = toLower(a[i]);
        char y = toLower(b[i]);
        if (x != y) {
            return x - y;
        }
        i++;
    }
    return (int)a.size() - (int)b.size(); // the shorter one comes first
}


template <class T, class Rule>
void stableSort(DynArray<T>& list, Rule before) {
    for (int i = 1; i < list.size(); i++) {
        T x = list.get(i); // the "card" we are inserting
        int j = i - 1;
        while (j >= 0 && before(x, list.get(j))) {
            list.get(j + 1) = list.get(j);// slide the bigger item one step right
            j--;
        }
        list.get(j + 1) = x; // drop the card into the gap
    }
}
#include "explorer.h"

// ======================================================================
// Chunk 2: the console and parser
// ======================================================================


// The few values that every part of the console shares.
struct State {
    int currentTick = 0; // the time counter (goes up by 1 per command line)
    bool quit = false; // set by the "exit" command
    int activescriptDepth = 0; // how many "run" commands are active (stops endless loops)
    Explorer explorer;
    istream* mergeInput = nullptr;
    bool echoMergeAnswers = false;
    bool checkingEnabled = false;
    bool invariantFailed = false;
    int checkedCommands = 0;
    bool skipInvariantCheck = false;
};



// The spec says time must be read only through now().
int now(const State& state) {
    return state.currentTick;
}


// One word of a command line, and how it was written.
struct Word {
    string wordtext;
    int wordkind = 0;// 0 = plain, 1 = "quoted", 2 = quote that was never closed
};


void processLines(istream& in, bool showCommands, State& state); // defined below; execute() needs it for "run"


void splitLine(const string& command, DynArray<Word>& commandWords) {


    int lineLength = command.size();
    int currentPosition = 0;


    while (true) {


        while (currentPosition < lineLength) {
            if (command[currentPosition] == ' ' || command[currentPosition] == '\t') {
                currentPosition++;
            }
            else {
                break;
            }
        }


        if (currentPosition >= lineLength) {
            return;
        }


        Word currentWord;


        if (command[currentPosition] == '"') {


            currentPosition++;
            currentWord.wordkind = 2;


            while (currentPosition < lineLength) {


                if (command[currentPosition] == '\\') {
                    if (currentPosition + 1 < lineLength &&
                        command[currentPosition + 1] == '"') {
                        currentWord.wordtext += '"';
                        currentPosition += 2;
                    }
                    else {
                        // Backslash is special only before a quote.
                        currentWord.wordtext += '\\';
                        currentPosition++;
                    }
                }
                else if (command[currentPosition] == '"') {


                    currentWord.wordkind = 1;
                    currentPosition++;
                    break;
                }
                else {
                    currentWord.wordtext += command[currentPosition];
                    currentPosition++;
                }
            }
        }
        else {
            while (currentPosition < lineLength) {


                if (command[currentPosition] == ' ' || command[currentPosition] == '\t') {
                    break;
                }


                currentWord.wordtext += command[currentPosition];
                currentPosition++;
            }
        }


        commandWords.push(currentWord);
    }
}


//Check whether a name is valid
bool isValidName(const string& name, int maximumLength, bool allowSymbols) {


    int nameLength = name.size();


    if (nameLength == 0 || nameLength > maximumLength) {
        return false;
    }


    for (int i = 0; i < nameLength; i++) {


        char currentCharacter = name[i];


        bool isAllowedSymbol = false;
        if ((currentCharacter == '.' || currentCharacter == '_' || currentCharacter == '-')) {
            isAllowedSymbol = true;
        }


        if (!isTokenChar(currentCharacter)) {


            if (!allowSymbols) {
                return false;
            }


            if (!isAllowedSymbol) {
                return false;
            }
        }
    }


    return true;
}


bool convertToNumber(const string& word, int& value) {
    if (word.size() == 0) {
        return false;
    }


    value = 0;


    for (int i = 0; i < (int)word.size(); i++) {


        if (word[i] < '0' || word[i] > '9') {
            return false;
        }


        int digit = word[i] - '0';


        if (value > (2147483647 - digit) / 10) {//overflow check it must be less than the value int can hold
            return false;
        }


        value = value * 10 + digit;
    }


    return true;
}

#include "Documents.h"
#include "CommitDAG.h"
#include "Bloom.h"
#include "BPlusTree.h"
#include "Graphs.h"
#include "BlockList.h"
#include "Merge.h"
#include "Integration.h"
#include "Invariant.h"

ExplorerNode* findStagedDocument(ExplorerNode* node) {
    if (node == nullptr) return nullptr;

    if (!node->isFolder && node->document != nullptr &&
        node->document->staged.size() > 0)
        return node;

    for (int i = 0; i < node->children.size(); i++) {
        ExplorerNode* found =
            findStagedDocument(node->children.get(i));
        if (found != nullptr) return found;
    }

    return nullptr;
}

bool handleExplorerCommand(const string& command,
    DynArray<Word>& words,
    State& state) {
    Explorer& explorer = state.explorer;
    string errorText;
    string result;

    if (command == "pwd") {
        cout << explorer.pathOf(explorer.getCurrentFolder()) << endl;
        return true;
    }

    if (command == "cd") {
        if (!explorer.changeFolder(words.get(1).wordtext, errorText))
            cout << "error: " << errorText << endl;
        return true;
    }

    if (command == "mkdir" || command == "new") {
        string name = words.get(1).wordtext;
        if (!isValidName(name, 32, true)) {
            cout << "error: invalid name \"" << name << "\"" << endl;
            return true;
        }

        string confirmation;
        if (!explorer.create(name, command == "mkdir", now(state),
            errorText, confirmation)) {
            cout << "error: " << errorText << endl;
        }
        else {
            rebuildSavedGraphs(explorer);
            if (!confirmation.empty())
                cout << confirmation << endl;
        }
        return true;
    }

    if (command == "open") {
        if (!explorer.open(words.get(1).wordtext, errorText))
            cout << "error: " << errorText << endl;
        return true;
    }

    if (command == "props") {
        result = explorer.properties(words.get(1).wordtext, errorText);
        if (!result.empty()) cout << result << endl;
        else cout << "error: " << errorText << endl;
        return true;
    }

    if (command == "star" || command == "unstar") {
        if (!explorer.setStar(words.get(1).wordtext,
            command == "star", errorText))
            cout << "error: " << errorText << endl;
        return true;
    }

    if (command == "ls") {
        string field = "name";
        bool descending = false;
        if (words.size() >= 2) {
            string option = words.get(1).wordtext;
            if (option == "name" || option == "modified" ||
                option == "size" || option == "ext")
                field = option;
            else if (option == "asc")
                descending = false;
            else if (option == "desc")
                descending = true;
            else {
                cout << "error: usage: ls [name|modified|size|ext] [asc|desc]"
                    << endl;
                return true;
            }
        }
        if (words.size() == 3) {
            string direction = words.get(2).wordtext;
            if (direction != "asc" && direction != "desc") {
                cout << "error: usage: ls [name|modified|size|ext] [asc|desc]"
                    << endl;
                return true;
            }
            descending = direction == "desc";
        }
        cout << explorer.listing(field, descending) << endl;
        return true;
    }

    if (command == "rm") {
        ExplorerNode* removing =
            explorer.resolve(words.get(1).wordtext);
        ExplorerNode* staged = findStagedDocument(removing);

        if (staged != nullptr) {
            cout << "error: " << staged->name
                << " has staged changes; save or discard first" << endl;
            return true;
        }
        if (!explorer.remove(words.get(1).wordtext, result))
            cout << "error: " << result << endl;
        else {
            rebuildSavedGraphs(explorer);
            cout << result << endl;
        }
        return true;
    }

    if (command == "bin") {
        cout << explorer.binListing() << endl;
        return true;
    }

    if (command == "restore") {
        int number = 0;
        if (!convertToNumber(words.get(1).wordtext, number)) {
            cout << "error: usage: restore <n>" << endl;
            return true;
        }

        if (!explorer.restore(number, result))
            cout << result << endl;
        else {
            rebuildSavedGraphs(explorer);
            cout << result << endl;
        }
        return true;
    }

    if (command == "emptybin") {
        string result = explorer.emptyBin();
        rebuildSavedGraphs(explorer);
        cout << result << endl;
        return true;
    }

    return false;
}


//4. Understand one command line, check it, run it
void execute(const string& line, State& state) {
    DynArray<Word> words;
    splitLine(line, words);

    if (words.isEmpty()) {
        return;
    }

    int n = words.size();
    string command = words.get(0).wordtext;
    const char* asUsage = "as <author> add|insert|edit|delete|embed";

    bool isAs = (command == "as");
    if (isAs) {
        if (n < 3) {
            cout << "error: usage: " << asUsage << endl;
            return;
        }
        command = "as " + words.get(2).wordtext;
    }

    const char* usage = nullptr;
    int minWords = 0;
    int maxWords = 0;

    if (command == "pwd") {
        usage = "pwd"; minWords = 1; maxWords = 1;
    }
    else if (command == "cd") {
        usage = "cd <path>"; minWords = 2; maxWords = 2;
    }
    else if (command == "ls") {
        usage = "ls [name|modified|size|ext] [asc|desc]";
        minWords = 1; maxWords = 3;
    }
    else if (command == "mkdir") {
        usage = "mkdir <name>"; minWords = 2; maxWords = 2;
    }
    else if (command == "new") {
        usage = "new <name>"; minWords = 2; maxWords = 2;
    }
    else if (command == "open") {
        usage = "open <name>"; minWords = 2; maxWords = 2;
    }
    else if (command == "star") {
        usage = "star <name>"; minWords = 2; maxWords = 2;
    }
    else if (command == "unstar") {
        usage = "unstar <name>"; minWords = 2; maxWords = 2;
    }
    else if (command == "props") {
        usage = "props <name>"; minWords = 2; maxWords = 2;
    }
    else if (command == "rm") {
        usage = "rm <name>"; minWords = 2; maxWords = 2;
    }
    else if (command == "bin") {
        usage = "bin"; minWords = 1; maxWords = 1;
    }
    else if (command == "restore") {
        usage = "restore <n>"; minWords = 2; maxWords = 2;
    }
    else if (command == "emptybin") {
        usage = "emptybin"; minWords = 1; maxWords = 1;
    }
    else if (command == "as add") {
        usage = "as <author> add \"text\""; minWords = 4; maxWords = 4;
    }
    else if (command == "as insert") {
        usage = "as <author> insert <n> \"text\"";
        minWords = 5; maxWords = 5;
    }
    else if (command == "as edit") {
        usage = "as <author> edit <n> \"text\"";
        minWords = 5; maxWords = 5;
    }
    else if (command == "as delete") {
        usage = "as <author> delete <n>"; minWords = 4; maxWords = 4;
    }
    else if (command == "as embed") {
        usage = "as <author> embed <name>"; minWords = 4; maxWords = 4;
    }
    else if (command == "show") {
        usage = "show"; minWords = 1; maxWords = 1;
    }
    else if (command == "authors") {
        usage = "authors"; minWords = 1; maxWords = 1;
    }
    else if (command == "save") {
        usage = "save"; minWords = 1; maxWords = 1;
    }
    else if (command == "discard") {
        usage = "discard"; minWords = 1; maxWords = 1;
    }
    else if (command == "log") {
        usage = "log"; minWords = 1; maxWords = 1;
    }
    else if (command == "view") {
        usage = "view <commit>"; minWords = 2; maxWords = 2;
    }
    else if (command == "fork") {
        usage = "fork <doc> <new-name>"; minWords = 3; maxWords = 3;
    }
    else if (command == "common") {
        usage = "common <doc1> <doc2>"; minWords = 3; maxWords = 3;
    }
    else if (command == "merge") {
        usage = "merge <incoming> into <current>";
        minWords = 4; maxWords = 4;
    }
    else if (command == "search") {
        usage = "search <word>"; minWords = 2; maxWords = 2;
    }
    else if (command == "backlinks") {
        usage = "backlinks"; minWords = 1; maxWords = 1;
    }
    else if (command == "related") {
        usage = "related <h>"; minWords = 2; maxWords = 2;
    }
    else if (command == "broken") {
        usage = "broken"; minWords = 1; maxWords = 1;
    }
    else if (command == "orphans") {
        usage = "orphans"; minWords = 1; maxWords = 1;
    }
    else if (command == "similar") {
        usage = "similar <k> [percent]"; minWords = 2; maxWords = 3;
    }
    else if (command == "block") {
        usage = "block <word>"; minWords = 2; maxWords = 2;
    }
    else if (command == "unblock") {
        usage = "unblock <word>"; minWords = 2; maxWords = 2;
    }
    else if (command == "blocked") {
        usage = "blocked"; minWords = 1; maxWords = 1;
    }
    else if (command == "fptest") {
        usage = "fptest <bloom|counting> <m> <k> <n>";
        minWords = 5; maxWords = 5;
    }
    else if (command == "check") {
        usage = "check on|off"; minWords = 2; maxWords = 2;
    }
    else if (command == "fuzz") {
        usage = "fuzz <seed> <count>"; minWords = 3; maxWords = 3;
    }
    else if (command == "run") {
        usage = "run <file>"; minWords = 2; maxWords = 2;
    }
    else if (command == "exit") {
        usage = "exit"; minWords = 1; maxWords = 1;
    }

    if (usage == nullptr) {
        if (isAs)
            cout << "error: usage: " << asUsage << endl;
        else
            cout << "error: unknown command \"" << command << "\"" << endl;
        return;
    }

    if (n < minWords || n > maxWords) {
        cout << "error: usage: " << usage << endl;
        return;
    }

    if (command == "as insert" || command == "as edit" ||
        command == "as delete") {
        int lineNumber = 0;
        if (!convertToNumber(words.get(3).wordtext, lineNumber)) {
            cout << "error: usage: " << usage << endl;
            return;
        }
    }

    if (isAs) {
        if (!isValidName(words.get(1).wordtext, 16, false)) {
            cout << "error: invalid author \""
                << words.get(1).wordtext << "\"" << endl;
            return;
        }

        if (command == "as add" || command == "as insert" ||
            command == "as edit") {
            Word& text = words.get(n - 1);
            if (text.wordkind != 1) {
                cout << "error: text must be inside double quotes" << endl;
                return;
            }
            if (text.wordtext.size() > 200) {
                cout << "error: line text is longer than 200 characters"
                    << endl;
                return;
            }
        }
    }

    if (command == "exit") {
        state.quit = true;
    }
    else if (command == "run") {
        ifstream file(words.get(1).wordtext.c_str());

        if (!file) {
            cout << "error: " << words.get(1).wordtext
                << " does not exist" << endl;
        }
        else if (state.activescriptDepth >= 8) {
            cout << "error: scripts are nested too deeply" << endl;
        }
        else {
            state.activescriptDepth++;
            processLines(file, true, state);
            state.activescriptDepth--;
        }
    }
    else if (handleCheckCommand(command, words, state)) {
    }
    else if (handleFuzzCommand(command, words, state)) {
    }
    else if (handleExplorerCommand(command, words, state)) {
    }
    else if (handleGraphCommand(command, words, state)) {
    }
    else if (handleBlocklistCommand(command, words)) {
    }
    else if (handleDocumentCommand(command, words, state)) {
    }
    else if (handleCommitCommand(command, words, state)) {
    }
    else if (handleMergeCommand(command, words, state)) {
    }
    else if (handleSearchCommand(command, words, state)) {
    }
    else if (handleSimilarityCommand(command, words, state)) {
    }
    else if (handleCountingFptest(command, words)) {
    }
    else if (handleBloomTest(command, words)) {
    }
    else {
        // Placeholder for commands implemented in later chunks.
        cout << "[stub t=" << now(state) << "] "
            << command << " (" << n << " words)";
        if (isAs && command != "as delete" && command != "as embed")
            cout << " text=[" << words.get(n - 1).wordtext << "]";
        cout << endl;
    }
}


void processLines(istream& in, bool showCommands, State& state) {
    istream* oldMergeInput = state.mergeInput;
    bool oldEchoMergeAnswers = state.echoMergeAnswers;
    state.mergeInput = &in;
    state.echoMergeAnswers = showCommands;

    string line;
    while (!state.quit) {
        string prompt = state.explorer.prompt() + " $ ";
        if (!showCommands) {
            cout << prompt;
        }


        if (!getline(in, line)) {
            break;
        }


        if (!line.empty() && line[line.size() - 1] == '\r') {
            line.erase(line.size() - 1);
        }


        bool blank = true;
        for (int i = 0; i < (int)line.size(); i++) {
            if (line[i] != ' ' && line[i] != '\t') {
                blank = false;
            }
        }


        if (blank || line[0] == '#') {
            continue;
        }


        if (showCommands) {
            cout << prompt << line << endl;
        }
        state.currentTick++;//one tick per command line 
        execute(line, state);
        checkAfterCommand(state);
    }
    state.mergeInput = oldMergeInput;
    state.echoMergeAnswers = oldEchoMergeAnswers;
}


int main(int argc, char* argv[]) {
    int exitStatus = 0;

    {
        State state;

        if (argc == 1) {
            processLines(cin, false, state);
        }
        else if (argc == 2) {
            ifstream script(argv[1]);

            if (!script) {
                cout << "error: " << argv[1] << " does not exist" << endl;
                exitStatus = 1;
            }
            else {
                // Startup scripts echo commands and run until EOF or "exit".
                processLines(script, true, state);
            }
        }
        else {
            cout << "error: usage: papertrail [script]" << endl;
            exitStatus = 1;
        }
    } // Local state and script objects are destroyed before the report.

    clearGraphs();
    clearGlobalIndex();
    commitTable().clear();
    clearBlocklist();

    if (!trackerReport()) {
        return 1;
    }

    return exitStatus;
}

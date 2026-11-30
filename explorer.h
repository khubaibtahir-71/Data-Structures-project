#pragma once
#include <iostream>
#include <string>
#include "DynArray.h"
#include "AVL.h"
using namespace std; 
struct ExplorerNode {
    string name;
    bool isFolder;
    ExplorerNode* parent;
    DynArray<ExplorerNode*> children;
    LineAVL text;

    unsigned long long fileId;
    unsigned long long rootCommitId;
    bool starred;
    int lineCount;
    int sizeBytes;
    int lastModifiedTick;

    int binNumber;
    string restoreParentPath;
    string restoreName;

    ExplorerNode(const string& nodeName, bool folder, ExplorerNode* owner)
        : name(nodeName), isFolder(folder), parent(owner), fileId(0),
        rootCommitId(0), starred(false), lineCount(0), sizeBytes(0),
        lastModifiedTick(0), binNumber(0) {
    }
};


class Explorer {
private:
    ExplorerNode* root;
    ExplorerNode* binRoot;
    ExplorerNode* currentFolder;
    ExplorerNode* currentDocument;

    HashMap<string, ExplorerNode*> pathTable;
    unsigned long long nextFileId;
    unsigned long long nextCommitId;
    int nextBinNumber;
    int documentCount;

    void destroyTree(ExplorerNode* node) {
        if (node == nullptr) return;
        for (int i = 0; i < node->children.size(); i++)
            destroyTree(node->children.get(i));
        delete node;
    }

    void removeChild(ExplorerNode* parent, ExplorerNode* child) {
        for (int i = 0; i < parent->children.size(); i++) {
            if (parent->children.get(i) == child) {
                for (int j = i; j + 1 < parent->children.size(); j++)
                    parent->children.get(j) = parent->children.get(j + 1);
                parent->children.pop();
                return;
            }
        }
    }

    ExplorerNode* findChild(ExplorerNode* parent, const string& name) const {
        if (parent == nullptr) return nullptr;
        for (int i = 0; i < parent->children.size(); i++) {
            ExplorerNode* child = parent->children.get(i);
            if (child->name == name) return child;
        }
        return nullptr;
    }

    void removePaths(ExplorerNode* node) {
        if (node == nullptr || node == binRoot) return;
        pathTable.remove(pathOf(node));
        for (int i = 0; i < node->children.size(); i++)
            removePaths(node->children.get(i));
    }

    void addPaths(ExplorerNode* node) {
        if (node == nullptr || node == binRoot) return;
        pathTable.put(pathOf(node), node);
        for (int i = 0; i < node->children.size(); i++)
            addPaths(node->children.get(i));
    }

    bool inside(ExplorerNode* node, ExplorerNode* ancestor) const {
        while (node != nullptr) {
            if (node == ancestor) return true;
            node = node->parent;
        }
        return false;
    }

    int countDocuments(ExplorerNode* node) const {
        if (node == nullptr) return 0;
        int total = node->isFolder ? 0 : 1;
        for (int i = 0; i < node->children.size(); i++)
            total += countDocuments(node->children.get(i));
        return total;
    }

    string extensionOf(const string& name) const {
        int dot = -1;
        for (int i = 0; i < (int)name.size(); i++)
            if (name[i] == '.') dot = i;
        return dot < 0 ? "" : name.substr(dot);
    }

    void sortFiles(DynArray<ExplorerNode*>& files,
        const string& field, bool descending) {
        stableSort(files, [=](ExplorerNode* a, ExplorerNode* b) {
            int cmp = 0;
            if (field == "name")
                cmp = compareNames(a->name, b->name);
            else if (field == "modified")
                cmp = a->lastModifiedTick - b->lastModifiedTick;
            else if (field == "size")
                cmp = a->sizeBytes - b->sizeBytes;
            else
                cmp = compareNames(extensionOf(a->name), extensionOf(b->name));

            return descending ? cmp > 0 : cmp < 0;
            });
    }

public:
    Explorer()
        : root(new ExplorerNode("", true, nullptr)),
        binRoot(new ExplorerNode("", true, nullptr)),
        currentFolder(root), currentDocument(nullptr),
        nextFileId(1), nextCommitId(1), nextBinNumber(1),
        documentCount(0) {
        pathTable.put("/", root);
    }

    ~Explorer() {
        destroyTree(root);
        destroyTree(binRoot);
    }

    Explorer(const Explorer&) = delete;
    Explorer& operator=(const Explorer&) = delete;

    ExplorerNode* getCurrentFolder() const { return currentFolder; }
    ExplorerNode* getCurrentDocument() const { return currentDocument; }

    string pathOf(ExplorerNode* node) const {
        if (node == root) return "/";
        if (node == nullptr || node == binRoot) return "";

        string parentPath = pathOf(node->parent);
        if (parentPath == "/") return parentPath + node->name;
        return parentPath + "/" + node->name;
    }

    ExplorerNode* resolve(const string& path) {
        if (path.empty()) return currentFolder;

        string absolute = (!path.empty() && path[0] == '/')
            ? "/" : pathOf(currentFolder);

        int i = 0;
        while (i < (int)path.size()) {
            while (i < (int)path.size() && path[i] == '/') i++;
            int start = i;
            while (i < (int)path.size() && path[i] != '/') i++;
            if (start == i) continue;

            string part = path.substr(start, i - start);

            if (part == ".") continue;

            if (part == "..") {
                if (absolute != "/") {
                    int slash = (int)absolute.find_last_of('/');
                    absolute = (slash == 0) ? "/" : absolute.substr(0, slash);
                }
                continue;
            }

            if (absolute != "/") absolute += "/";
            absolute += part;
        }

        ExplorerNode** found = pathTable.get(absolute);
        return found == nullptr ? nullptr : *found;
    }

    string prompt() const {
        DynArray<string> parts;
        for (ExplorerNode* n = currentFolder; n != root; n = n->parent)
            parts.push(n->name);
        if (currentDocument != nullptr)
            parts.push(currentDocument->name);

        string full = "root";
        for (int i = parts.size() - 1; i >= 0; i--)
            full += " > " + parts.get(i);

        if (full.size() <= 40) return full;

        string tail;
        int first = parts.size() - 1;
        if (first >= 0) {
            tail = parts.get(first);
            first--;
        }
        while (first >= 0) {
            string candidate = parts.get(first) + " > " + tail;
            if (string("root > ... > ").size() + candidate.size() > 40)
                break;
            tail = candidate;
            first--;
        }
        return "root > ... > " + tail;
    }

    bool create(const string& name, bool folder, int tick,
        string& errorText, string& confirmation) {
        if (findChild(currentFolder, name) != nullptr) {
            errorText = name + " already exists in " + pathOf(currentFolder);
            return false;
        }
        if (!folder && documentCount >= 50) {
            errorText = "limit of 50 documents reached";
            return false;
        }

        ExplorerNode* node = new ExplorerNode(name, folder, currentFolder);
        if (!folder) {
            node->fileId = nextFileId++;
            node->rootCommitId = nextCommitId++;
            node->lastModifiedTick = tick;
            documentCount++;
            confirmation = "created " + name + " (F" +
                to_string((long long)node->fileId) + ")";
        }

        currentFolder->children.push(node);
        addPaths(node);
        return true;
    }

    bool changeFolder(const string& path, string& errorText) {
        ExplorerNode* node = resolve(path);
        if (node == nullptr) {
            errorText = path + " does not exist";
            return false;
        }
        if (!node->isFolder) {
            errorText = node->name + " is not a folder";
            return false;
        }
        if (path == ".." && currentFolder == root) {
            errorText = "already at the root";
            return false;
        }
        currentFolder = node;
        currentDocument = nullptr;
        return true;
    }

    bool open(const string& path, string& errorText) {
        ExplorerNode* node = resolve(path);
        if (node == nullptr) {
            errorText = path + " does not exist";
            return false;
        }
        if (node->isFolder) {
            errorText = node->name + " is a folder, not a document";
            return false;
        }
        currentDocument = node;
        return true;
    }

    bool remove(const string& path, string& result) {
        ExplorerNode* node = resolve(path);
        if (node == nullptr || node == root) {
            result = path + " does not exist";
            return false;
        }

        ExplorerNode* oldParent = node->parent;
        node->restoreParentPath = pathOf(oldParent);
        node->restoreName = node->name;
        node->binNumber = nextBinNumber++;

        removePaths(node);
        removeChild(oldParent, node);

        if (inside(currentFolder, node)) currentFolder = oldParent;
        if (inside(currentDocument, node)) currentDocument = nullptr;

        node->parent = binRoot;
        binRoot->children.push(node);

        result = "moved " + node->name + (node->isFolder ? "/" : "") +
            " to the recycle bin as item " + to_string((long long)node->binNumber);
        return true;
    }

    bool restore(int number, string& result) {
        ExplorerNode* node = nullptr;
        for (int i = 0; i < binRoot->children.size(); i++)
            if (binRoot->children.get(i)->binNumber == number)
                node = binRoot->children.get(i);

        if (node == nullptr) {
            result = "error: the bin has no item " +
                to_string((long long)number);
            return false;
        }

        ExplorerNode* parent = resolve(node->restoreParentPath);
        bool parentMissing = parent == nullptr || !parent->isFolder;
        if (parentMissing) parent = root;

        string chosenName = node->restoreName;
        bool nameTaken = findChild(parent, chosenName) != nullptr;
        if (nameTaken) {
            int dot = -1;
            for (int i = 0; i < (int)chosenName.size(); i++)
                if (chosenName[i] == '.') dot = i;

            string base = dot < 0 ? chosenName : chosenName.substr(0, dot);
            string ext = dot < 0 ? "" : chosenName.substr(dot);
            string original = chosenName;
            do {
                chosenName = base + "_restored" + ext;
                base += "_restored";
            } while (findChild(parent, chosenName) != nullptr);
            (void)original;
        }

        removeChild(binRoot, node);
        node->name = chosenName;
        node->parent = parent;
        node->binNumber = 0;
        parent->children.push(node);
        addPaths(node);

        result = "restored " + pathOf(node);
        if (parentMissing)
            result += " (its folder " + node->restoreParentPath +
            " is not available)";
        if (nameTaken)
            result += " (the original name was taken)";
        return true;
    }

    string binListing() const {
        if (binRoot->children.isEmpty()) return "the bin is empty";

        string result;
        for (int i = 0; i < binRoot->children.size(); i++) {
            ExplorerNode* node = binRoot->children.get(i);
            if (!result.empty()) result += "\n";
            result += to_string((long long)node->binNumber) + " " +
                node->name + (node->isFolder ? "/" : "") +
                " from " + node->restoreParentPath;
            if (node->isFolder)
                result += " (" +
                to_string((long long)countDocuments(node)) +
                " documents)";
        }
        return result;
    }

    string emptyBin() {
        int items = binRoot->children.size();
        int documents = 0;
        for (int i = 0; i < items; i++)
            documents += countDocuments(binRoot->children.get(i));

        while (!binRoot->children.isEmpty()) {
            ExplorerNode* node = binRoot->children.pop();
            destroyTree(node);
        }
        documentCount -= documents;

        return "emptied the bin: " + to_string((long long)items) +
            (items == 1 ? " item deleted permanently, " :
                " items deleted permanently, ") +
            to_string((long long)documents) + " documents freed";
    }

    bool setStar(const string& path, bool value, string& errorText) {
        ExplorerNode* node = resolve(path);
        if (node == nullptr) {
            errorText = path + " does not exist";
            return false;
        }
        if (node->isFolder) {
            errorText = "only files can be starred";
            return false;
        }
        if (node->starred == value) {
            errorText = node->name + (value ? " is already starred" :
                " is not starred");
            return false;
        }
        node->starred = value;
        return true;
    }

    string properties(const string& path, string& errorText)  {
        ExplorerNode* node = resolve(path);
        if (node == nullptr) {
            errorText = path + " does not exist";
            return "";
        }
        if (node->isFolder) {
            errorText = "only files have properties";
            return "";
        }

        string ext = extensionOf(node->name);
        return "name: " + node->name +
            "\nextension: " + (ext.empty() ? "(none)" : ext) +
            "\nlines: " + to_string((long long)node->lineCount) +
            "\nsize: " + to_string((long long)node->sizeBytes) + " bytes" +
            "\nlast modified: t=" +
            to_string((long long)node->lastModifiedTick) +
            "\nstarred: " + (node->starred ? "yes" : "no");
    }

    string listing(const string& field, bool descending) {
        DynArray<ExplorerNode*> starredFiles, folders, files;
        for (int i = 0; i < currentFolder->children.size(); i++) {
            ExplorerNode* node = currentFolder->children.get(i);
            if (node->isFolder) folders.push(node);
            else if (node->starred) starredFiles.push(node);
            else files.push(node);
        }

        sortFiles(starredFiles, field, descending);
        sortFiles(files, field, descending);
        stableSort(folders, [](ExplorerNode* a, ExplorerNode* b) {
            return compareNames(a->name, b->name) < 0;
            });

        string result;
        for (int group = 0; group < 3; group++) {
            DynArray<ExplorerNode*>* list =
                group == 0 ? &starredFiles : (group == 1 ? &folders : &files);
            for (int i = 0; i < list->size(); i++) {
                ExplorerNode* node = list->get(i);
                if (!result.empty()) result += "\n";
                result += node->starred ? "* " : "";
                result += node->name + (node->isFolder ? "/" : "");
                if (!node->isFolder) {
                    result += "\t" + to_string((long long)node->lineCount) +
                        " lines\t" + to_string((long long)node->sizeBytes) +
                        " B\tt=" +
                        to_string((long long)node->lastModifiedTick);
                }
            }
        }
        return result.empty() ? "the folder is empty" : result;
    }
};

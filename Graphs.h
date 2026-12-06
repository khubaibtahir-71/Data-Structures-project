#pragma once

#include <iostream>
#include <string>
using namespace std;
struct GraphEdge {
    unsigned long long otherID;
    int count;
};

struct GraphMissing {
    string name;
    int count;
};

struct GraphVertex {
    unsigned long long fileID;
    DynArray<GraphEdge> outgoing;
    DynArray<GraphEdge> incoming;
    DynArray<GraphMissing> unresolved;

    GraphVertex(unsigned long long id) {
        fileID = id;
    }
};

class DocumentGraph {
private:
    DynArray<GraphVertex*> vertices;

public:
    ~DocumentGraph() {
        clear();
    }

    void clear() {
        for (int i = 0; i < vertices.size(); i++)
            delete vertices.get(i);
        vertices.clear();
    }

    void clearAndFree() {
        clear();
        vertices.release();
    }

    GraphVertex* find(unsigned long long fileID) {
        for (int i = 0; i < vertices.size(); i++)
            if (vertices.get(i)->fileID == fileID)
                return vertices.get(i);
        return nullptr;
    }

    GraphVertex* addVertex(unsigned long long fileID) {
        GraphVertex* old = find(fileID);
        if (old != nullptr) return old;

        GraphVertex* vertex = new GraphVertex(fileID);
        vertices.push(vertex);
        return vertex;
    }

    void addReference(unsigned long long sourceID,
        ExplorerNode* target, const string& unresolvedName) {
        GraphVertex* source = addVertex(sourceID);

        if (target == nullptr) {
            for (int i = 0; i < source->unresolved.size(); i++) {
                if (source->unresolved.get(i).name == unresolvedName) {
                    source->unresolved.get(i).count++;
                    return;
                }
            }

            GraphMissing missing;
            missing.name = unresolvedName;
            missing.count = 1;
            source->unresolved.push(missing);
            return;
        }

        GraphVertex* destination = addVertex(target->fileId);

        for (int i = 0; i < source->outgoing.size(); i++) {
            if (source->outgoing.get(i).otherID == target->fileId) {
                source->outgoing.get(i).count++;
                for (int j = 0; j < destination->incoming.size(); j++)
                    if (destination->incoming.get(j).otherID == sourceID)
                        destination->incoming.get(j).count++;
                return;
            }
        }

        GraphEdge out;
        out.otherID = target->fileId;
        out.count = 1;
        source->outgoing.push(out);

        GraphEdge in;
        in.otherID = sourceID;
        in.count = 1;
        destination->incoming.push(in);
    }

    bool findPath(unsigned long long start, unsigned long long goal,
        DynArray<unsigned long long>& path) {
        path.clear();

        Stack<unsigned long long> pending;
        HashMap<unsigned long long, bool> seen;
        HashMap<unsigned long long, unsigned long long> parent;

        pending.push(start);
        seen.put(start, true);
        parent.put(start, 0);

        while (!pending.isEmpty()) {
            unsigned long long current = pending.pop();

            if (current == goal) {
                unsigned long long at = goal;
                while (at != 0) {
                    path.push(at);
                    if (at == start) break;
                    unsigned long long* previous = parent.get(at);
                    if (previous == nullptr) break;
                    at = *previous;
                }

                for (int i = 0, j = path.size() - 1; i < j; i++, j--) {
                    unsigned long long temp = path.get(i);
                    path.get(i) = path.get(j);
                    path.get(j) = temp;
                }
                return true;
            }

            GraphVertex* vertex = find(current);
            if (vertex == nullptr) continue;

            for (int i = vertex->outgoing.size() - 1; i >= 0; i--) {
                unsigned long long next = vertex->outgoing.get(i).otherID;
                if (seen.contains(next)) continue;
                seen.put(next, true);
                parent.put(next, current);
                pending.push(next);
            }
        }
        return false;
    }

    bool findCycle(DynArray<unsigned long long>& cycle) {
        for (int i = 0; i < vertices.size(); i++) {
            GraphVertex* source = vertices.get(i);

            for (int j = 0; j < source->outgoing.size(); j++) {
                DynArray<unsigned long long> path;
                if (findPath(source->outgoing.get(j).otherID,
                    source->fileID, path)) {
                    cycle.clear();
                    cycle.push(source->fileID);
                    for (int k = 0; k < path.size(); k++)
                        cycle.push(path.get(k));
                    return true;
                }
            }
        }
        return false;
    }
};

inline DocumentGraph& linkGraph() {
    static DocumentGraph graph;
    return graph;
}

inline DocumentGraph& embedGraph() {
    static DocumentGraph graph;
    return graph;
}

inline ExplorerNode* resolveGraphReference(Explorer& explorer,
    ExplorerNode* source, const string& name) {
    string path = name;

    if (name.empty() || name[0] != '/') {
        string folder = explorer.pathOf(source->parent);
        if (folder == "/")
            path = "/" + name;
        else
            path = folder + "/" + name;
    }

    ExplorerNode* target = explorer.resolve(path);
    if (target == nullptr || target->isFolder)
        return nullptr;
    return target;
}

inline void addGraphReferences(DocumentGraph& graph, Explorer& explorer,
    ExplorerNode* source, const string& text, bool embeds) {
    string opening = embeds ? "{{embed:" : "[[";
    string closing = embeds ? "}}" : "]]";
    size_t position = 0;

    while (true) {
        size_t start = text.find(opening, position);
        if (start == string::npos) return;

        size_t end = text.find(closing, start + opening.size());
        if (end == string::npos) return;

        string name = text.substr(start + opening.size(),
            end - start - opening.size());

        if (!name.empty()) {
            ExplorerNode* target =
                resolveGraphReference(explorer, source, name);
            graph.addReference(source->fileId, target, name);
        }

        position = end + closing.size();
    }
}

inline void addTextToGraph(DocumentGraph& graph, Explorer& explorer,
    ExplorerNode* file, LineAVL& text, bool embeds) {
    for (int i = 1; i <= text.size(); i++) {
        LineAVL::Node* line = text.select(i);
        addGraphReferences(graph, explorer, file, line->text, embeds);
    }
}

inline void buildGraph(DocumentGraph& graph, Explorer& explorer,
    bool embeds, ExplorerNode* overrideFile = nullptr,
    LineAVL* overrideText = nullptr) {
    graph.clear();

    DynArray<ExplorerNode*> files;
    collectLiveDocuments(explorer.getRoot(), files);
    stableSort(files, [](ExplorerNode* a, ExplorerNode* b) {
        return a->fileId < b->fileId;
        });

    for (int i = 0; i < files.size(); i++)
        graph.addVertex(files.get(i)->fileId);

    for (int i = 0; i < files.size(); i++) {
        ExplorerNode* file = files.get(i);

        if (file == overrideFile && overrideText != nullptr) {
            addTextToGraph(graph, explorer, file, *overrideText, embeds);
        }
        else {
            DocumentData saved(file->document->head);
            addTextToGraph(graph, explorer, file, saved.text, embeds);
        }
    }
}

inline bool validateDocumentEmbeds(Explorer& explorer,
    ExplorerNode* file, LineAVL* proposedText, string& cycleText) {
    DocumentGraph proposed;
    buildGraph(proposed, explorer, true, file, proposedText);

    DynArray<unsigned long long> cycle;
    if (!proposed.findCycle(cycle))
        return true;

    cycleText.clear();
    for (int i = 0; i < cycle.size(); i++) {
        ExplorerNode* node =
            findIndexedFile(explorer.getRoot(), cycle.get(i));
        if (i > 0) cycleText += " -> ";
        cycleText += node == nullptr ? "?" : node->name;
    }
    return false;
}

inline void rebuildSavedGraphs(Explorer& explorer) {
    buildGraph(linkGraph(), explorer, false);
    buildGraph(embedGraph(), explorer, true);
}

inline void clearGraphs() {
    linkGraph().clearAndFree();
    embedGraph().clearAndFree();
}

inline string graphName(Explorer& explorer, ExplorerNode* current,
    unsigned long long fileID) {
    ExplorerNode* file = findIndexedFile(explorer.getRoot(), fileID);
    if (file == nullptr) return "?";

    if (current != nullptr && current->parent == file->parent)
        return file->name;
    return explorer.pathOf(file);
}

inline void printCycle(Explorer& explorer,
    const string& cycleText) {
    cout << "  " << cycleText << endl;
}

inline void expandEmbeddedFile(Explorer& explorer, ExplorerNode* file,
    int depth, HashMap<unsigned long long, bool>& openFiles);

inline void expandEmbedsInLine(Explorer& explorer, ExplorerNode* source,
    const string& text, int depth,
    HashMap<unsigned long long, bool>& openFiles) {
    size_t position = 0;

    while (true) {
        size_t start = text.find("{{embed:", position);
        if (start == string::npos) return;
        size_t end = text.find("}}", start + 8);
        if (end == string::npos) return;

        string name = text.substr(start + 8, end - start - 8);
        ExplorerNode* target =
            resolveGraphReference(explorer, source, name);

        if (target != nullptr)
            expandEmbeddedFile(explorer, target, depth + 1, openFiles);

        position = end + 2;
    }
}

inline void expandEmbeddedFile(Explorer& explorer, ExplorerNode* file,
    int depth, HashMap<unsigned long long, bool>& openFiles) {
    if (depth > 8) return;

    if (openFiles.contains(file->fileId)) {
        for (int i = 0; i < depth * 4; i++) cout << " ";
        cout << "[embed cycle skipped]" << endl;
        return;
    }

    openFiles.put(file->fileId, true);

    for (int i = 1; i <= file->document->text.size(); i++) {
        LineAVL::Node* line = file->document->text.select(i);
        for (int j = 0; j < depth * 4; j++) cout << " ";
        cout << "[" << line->author << "] " << line->text << endl;
        expandEmbedsInLine(explorer, file, line->text,
            depth, openFiles);
    }

    openFiles.remove(file->fileId);
}

inline bool handleGraphCommand(const string& command,
    DynArray<Word>& words, State& state) {
    Explorer& explorer = state.explorer;
    ExplorerNode* current = explorer.getCurrentDocument();

    if (command == "as embed") {
        if (current == nullptr || current->document == nullptr) {
            cout << "error: no document is open" << endl;
            return true;
        }

        string name = words.get(3).wordtext;
        ExplorerNode* target =
            resolveGraphReference(explorer, current, name);

        if (target == nullptr) {
            cout << "error: " << name << " does not exist" << endl;
            return true;
        }

        DynArray<unsigned long long> path;
        if (embedGraph().findPath(target->fileId, current->fileId, path)) {
            cout << "error: embed rejected, it would create a cycle" << endl;
            string cycle;
            for (int i = 0; i < path.size(); i++) {
                ExplorerNode* node =
                    findIndexedFile(explorer.getRoot(), path.get(i));
                if (i > 0) cycle += " -> ";
                cycle += node == nullptr ? "?" : node->name;
            }
            cycle += " -> " + target->name;
            printCycle(explorer, cycle);
            return true;
        }

        string result;
        string line = "{{embed:" + name + "}}";
        if (current->document->insert(current->document->text.size() + 1,
            line, words.get(1).wordtext, result))
            cout << result << endl;
        else
            cout << "error: " << result << endl;
        return true;
    }

    if (command == "show") {
        if (current == nullptr || current->document == nullptr) {
            cout << "error: no document is open" << endl;
            return true;
        }

        HashMap<unsigned long long, bool> openFiles;
        openFiles.put(current->fileId, true);

        for (int i = 1; i <= current->document->text.size(); i++) {
            LineAVL::Node* line = current->document->text.select(i);
            cout << i << " [" << line->author << "] "
                << line->text << endl;
            expandEmbedsInLine(explorer, current, line->text, 0, openFiles);
        }

        GraphVertex* vertex = linkGraph().find(current->fileId);
        int linksOut = 0;
        int backlinks = 0;
        if (vertex != nullptr) {
            for (int i = 0; i < vertex->outgoing.size(); i++)
                linksOut += vertex->outgoing.get(i).count;
            for (int i = 0; i < vertex->incoming.size(); i++)
                backlinks += vertex->incoming.get(i).count;
        }

        cout << current->name << " | head c"
            << current->document->head->commitID << " | "
            << current->document->text.size() << " lines | staged "
            << current->document->staged.size() << " | links out "
            << linksOut << " | backlinks " << backlinks
            << " | blocked " << countBlockedLines(current) << endl;
        return true;
    }

    if (command == "backlinks") {
        if (current == nullptr) {
            cout << "error: no document is open" << endl;
            return true;
        }

        GraphVertex* vertex = linkGraph().find(current->fileId);
        if (vertex != nullptr) {
            for (int i = 0; i < vertex->incoming.size(); i++) {
                GraphEdge edge = vertex->incoming.get(i);
                cout << graphName(explorer, current, edge.otherID);
                if (edge.count > 1) cout << " (" << edge.count << ")";
                cout << endl;
            }
        }
        return true;
    }

    if (command == "related") {
        int distanceLimit = 0;
        if (!convertToNumber(words.get(1).wordtext, distanceLimit) ||
            distanceLimit < 0) {
            cout << "error: usage: related <h>" << endl;
            return true;
        }
        if (current == nullptr) {
            cout << "error: no document is open" << endl;
            return true;
        }

        struct Visit {
            unsigned long long fileID;
            int distance;
        };

        RingQueue<Visit> pending;
        HashMap<unsigned long long, bool> seen;
        Visit first;
        first.fileID = current->fileId;
        first.distance = 0;
        pending.push(first);
        seen.put(first.fileID, true);

        while (!pending.isEmpty()) {
            Visit item = pending.pop();
            if (item.distance == distanceLimit) continue;

            GraphVertex* vertex = linkGraph().find(item.fileID);
            if (vertex == nullptr) continue;

            for (int i = 0; i < vertex->outgoing.size(); i++) {
                unsigned long long next = vertex->outgoing.get(i).otherID;
                if (seen.contains(next)) continue;

                seen.put(next, true);
                Visit nextVisit;
                nextVisit.fileID = next;
                nextVisit.distance = item.distance + 1;
                pending.push(nextVisit);

                cout << nextVisit.distance << " "
                    << graphName(explorer, current, next) << endl;
            }
        }
        return true;
    }

    if (command == "broken" || command == "orphans") {
        DynArray<ExplorerNode*> files;
        collectLiveDocuments(explorer.getRoot(), files);
        stableSort(files, [](ExplorerNode* a, ExplorerNode* b) {
            return a->fileId < b->fileId;
            });

        bool printed = false;
        for (int i = 0; i < files.size(); i++) {
            ExplorerNode* file = files.get(i);
            GraphVertex* links = linkGraph().find(file->fileId);
            GraphVertex* embeds = embedGraph().find(file->fileId);

            if (command == "broken") {
                if (links != nullptr) {
                    for (int j = 0; j < links->unresolved.size(); j++) {
                        GraphMissing missing = links->unresolved.get(j);
                        cout << graphName(explorer, current, file->fileId)
                            << " -> " << missing.name << " (link)";
                        if (missing.count > 1)
                            cout << " (" << missing.count << ")";
                        cout << endl;
                        printed = true;
                    }
                }
                if (embeds != nullptr) {
                    for (int j = 0; j < embeds->unresolved.size(); j++) {
                        GraphMissing missing = embeds->unresolved.get(j);
                        cout << graphName(explorer, current, file->fileId)
                            << " -> " << missing.name << " (embed)";
                        if (missing.count > 1)
                            cout << " (" << missing.count << ")";
                        cout << endl;
                        printed = true;
                    }
                }
            }
            else if (links == nullptr || links->incoming.isEmpty()) {
                cout << graphName(explorer, current, file->fileId) << endl;
                printed = true;
            }
        }

        if (!printed && command == "broken")
            cout << "no broken links or embeds" << endl;
        return true;
    }

    return false;
}

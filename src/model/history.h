#pragma once

#include "tiles.h"

// One drawing surface: recent actions stay editable ("live"), older ones are
// baked into tiles. Undo and redo cover the last "depth" changes.
class History {
public:
    int depth = 30;
    TileMap baked;
    QVector<Action> live;
    bool dirty = false;  // changed since the last save
    quint64 revision = newRevision();  // different after every change

    void add(const Action &action) {
        apply({int(live.size()), {}, {action}, false, {}});
        // Bake the oldest, unless undo still needs it as a separate action.
        while (live.size() > depth && !undoNeeds(live.first().id)) {
            baked.bake(live.takeFirst());
            for (Step &step : undoSteps) {  // everything moved down one place
                step.index = qMax(0, step.index - 1);
            }
            revision = newRevision();
        }
    }

    // Changes a live action (move, resize).
    void replace(const Action &after) {
        int i = indexOf(after.id);
        if (i >= 0) {
            apply({i, {live[i]}, {after}, false, {}});
        }
    }

    void remove(quint64 id) {
        int i = indexOf(id);
        if (i >= 0) {
            apply({i, {live[i]}, {}, false, {}});
        }
    }

    bool clear() {
        if (live.isEmpty() && baked.tiles.isEmpty()) {
            return false;
        }
        apply({0, live, {}, true, baked});
        return true;
    }

    bool undo() {
        if (undoSteps.isEmpty()) {
            return false;
        }
        Step step = undoSteps.takeLast();
        swapActions(step.index, step.added, step.removed);
        if (step.cleared) {
            baked = step.bakedBefore;
        }
        redoSteps.append(step);
        dirty = true;
        revision = newRevision();
        return true;
    }

    bool redo() {
        if (redoSteps.isEmpty()) {
            return false;
        }
        Step step = redoSteps.takeLast();
        swapActions(step.index, step.removed, step.added);
        if (step.cleared) {
            baked = TileMap();
        }
        undoSteps.append(step);
        dirty = true;
        revision = newRevision();
        return true;
    }

    int indexOf(quint64 id) const {
        for (int i = 0; i < live.size(); ++i) {
            if (live[i].id == id) {
                return i;
            }
        }
        return -1;
    }

    // Everything as pixels, without changing what can be undone. For saving.
    TileMap flattened() const {
        TileMap all = baked;
        for (const Action &action : live) {
            all.bake(action);
        }
        return all;
    }

private:
    struct Step {
        int index;
        QVector<Action> removed;
        QVector<Action> added;
        bool cleared;
        TileMap bakedBefore;
    };
    QVector<Step> undoSteps, redoSteps;

    void apply(const Step &step) {
        swapActions(step.index, step.removed, step.added);
        if (step.cleared) {
            baked = TileMap();
        }
        undoSteps.append(step);
        redoSteps.clear();
        while (undoSteps.size() > depth) {
            undoSteps.removeFirst();
        }
        dirty = true;
        revision = newRevision();
    }

    // True if some undo step would take this action out or put it back
    // (you moved or resized it recently).
    bool undoNeeds(quint64 id) const {
        for (const Step &step : undoSteps) {
            for (const Action &before : step.removed) {
                if (before.id == id) {
                    return true;
                }
            }
        }
        return false;
    }

    static quint64 newRevision() {
        static quint64 last = 0;
        return ++last;
    }

    void swapActions(int index, const QVector<Action> &out,
                     const QVector<Action> &in) {
        for (const Action &action : out) {
            int i = indexOf(action.id);
            if (i >= 0) {
                live.removeAt(i);
            }
        }
        int at = qMin(index, int(live.size()));
        for (const Action &action : in) {
            live.insert(at++, action);
        }
    }
};

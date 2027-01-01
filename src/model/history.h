#pragma once

#include "tiles.h"

// One drawing surface, from bottom to top:
//  - baked: pixels read from a saved file,
//  - old:   locked actions. Still shapes, so they stay sharp at any zoom,
//  - live:  the newest actions, which you can still select and undo.
class History {
public:
    int depth = 30;
    TileMap baked;
    QVector<Action> old;
    QVector<Action> live;
    bool dirty = false;  // changed since the last save
    quint64 revision = newRevision();  // different after every change
    // Stays the same while new actions are only added on top, so the screen
    // can draw just those instead of starting again.
    quint64 rewritten = revision;

    void add(const Action &action) {
        quint64 before = rewritten;
        apply({int(live.size()), {}, {action}, false, {}, {}});
        rewritten = before;  // only added on top
        // Lock the oldest, unless undo still needs to change it.
        while (live.size() > depth && !undoNeeds(live.first().id)) {
            old.append(live.takeFirst());
            for (Step &step : undoSteps) {  // everything moved down one place
                step.index = qMax(0, step.index - 1);
            }
        }
    }

    // Changes a live action (move, resize).
    void replace(const Action &after) {
        int i = indexOf(after.id);
        if (i >= 0) {
            apply({i, {live[i]}, {after}, false, {}, {}});
        }
    }

    void remove(quint64 id) {
        int i = indexOf(id);
        if (i >= 0) {
            apply({i, {live[i]}, {}, false, {}, {}});
        }
    }

    bool clear() {
        if (isEmpty()) {
            return false;
        }
        apply({0, live, {}, true, baked, old});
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
            old = step.oldBefore;
        }
        redoSteps.append(step);
        dirty = true;
        revision = rewritten = newRevision();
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
            old.clear();
        }
        undoSteps.append(step);
        dirty = true;
        revision = rewritten = newRevision();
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

    bool isEmpty() const {
        return baked.tiles.isEmpty() && old.isEmpty() && live.isEmpty();
    }

    // Everything as pixels, without changing what can be undone. For saving.
    TileMap flattened() const {
        TileMap all = baked;
        for (const Action &action : old) {
            all.bake(action);
        }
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
        QVector<Action> oldBefore;
    };
    QVector<Step> undoSteps, redoSteps;

    void apply(const Step &step) {
        swapActions(step.index, step.removed, step.added);
        if (step.cleared) {
            baked = TileMap();
            old.clear();
        }
        undoSteps.append(step);
        redoSteps.clear();
        while (undoSteps.size() > depth) {
            undoSteps.removeFirst();
        }
        dirty = true;
        revision = rewritten = newRevision();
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

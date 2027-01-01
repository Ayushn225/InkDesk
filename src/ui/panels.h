#pragma once

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <functional>

struct BoardStyle {
    int theme = 3;    // White, Cream, Blue, Slate, Black
    int opacity = 65; // percent
    int spacing = 35; // pixels
    int pattern = 0;  // Plain, Dots, Lines, Grid, Polka
};

struct AppSettings {
    int undoDepth = 30;
    QString folder;
    int smoothing = 1;  // Low, Medium, High
    bool verticalToolbar = false;
    QString showKey = "Ctrl+Alt+A";  // Qt writes Cmd as "Ctrl"
    QString sheetKey = "Ctrl+E";
};

// True if the two system-wide shortcuts are the same, or would take over one
// that InkDesk already uses.
inline bool shortcutsClash(const QString &show, const QString &sheet) {
    static const QStringList used = {
        "Ctrl+Z", "Ctrl+Shift+Z", "Ctrl+K", "Ctrl+P", "Ctrl+T", "Ctrl+N",
        "Ctrl+O", "Ctrl+S", "Ctrl+W", "Ctrl+Q", "Ctrl+,", "Ctrl+V", "Ctrl+D",
        "Ctrl+C", "Ctrl+X", "Ctrl+=", "Ctrl++", "Ctrl+-", "Ctrl+0", "Ctrl+1"};
    return show == sheet || used.contains(show) || used.contains(sheet);
}

inline QColor themeColor(int theme) {
    static const char *colors[] = {"#f8fafc", "#fdf3d7", "#e8effc", "#1e293b",
                                   "#171717"};
    return QColor(colors[qBound(0, theme, 4)]);
}

// Dots, lines or grid inside "area". "unit" is the size of one screen point.
inline void drawPattern(QPainter &p, const QRectF &area, QPointF offset, qreal step,
                        qreal unit, const BoardStyle &style) {
    if (style.pattern == 0 || step < 6) {
        return;
    }
    QColor mark = style.theme >= 3 ? QColor(255, 255, 255, 45) : QColor(0, 0, 0, 40);
    qreal startX = area.left() + std::fmod(offset.x(), step);
    qreal startY = area.top() + std::fmod(offset.y(), step);

    p.save();
    p.setClipRect(area, Qt::IntersectClip);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(mark, unit));
    if (style.pattern == 2 || style.pattern == 3) {  // lines, grid
        for (qreal y = startY; y < area.bottom(); y += step) {
            p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        }
        for (qreal x = startX; style.pattern == 3 && x < area.right(); x += step) {
            p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
        }
    } else {  // dots, polka (bigger dots, every other row shifted)
        qreal radius = (style.pattern == 4 ? 4 : 1.5) * unit;
        p.setPen(Qt::NoPen);
        p.setBrush(mark);
        int row = 0;
        for (qreal y = startY; y < area.bottom(); y += step, ++row) {
            qreal shift = style.pattern == 4 && row % 2 ? step / 2 : 0;
            for (qreal x = startX + shift; x < area.right(); x += step) {
                p.drawEllipse(QPointF(x, y), radius, radius);
            }
        }
    }
    p.restore();
}

// A clickable picture used in the panel. "paint" draws it inside its box.
class Tile : public QAbstractButton {
public:
    Tile(const QString &name, const QString &label,
         std::function<void(QPainter &, QRectF, bool)> paint, QSize size)
        : picture(paint) {
        setObjectName(name);
        setText(label);
        setCheckable(true);
        setAutoExclusive(true);  // one choice per row
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(size);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QRectF box(2, 2, width() - 4, text().isEmpty() ? height() - 4 : height() - 22);
        picture(p, box, isChecked());
        if (!text().isEmpty()) {
            QFont font = p.font();
            font.setPixelSize(11);
            font.setBold(isChecked());
            p.setFont(font);
            p.setPen(QColor(17, 17, 17));
            p.drawText(QRectF(0, height() - 17, width(), 16), Qt::AlignCenter, text());
        }
    }

private:
    std::function<void(QPainter &, QRectF, bool)> picture;
};

// Small pictures for the three modes: 0 default, 1 whiteboard, 2 PDF.
inline void drawModeIcon(QPainter &p, QRectF box, int mode) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#374151"), 1.5, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    QPointF c = box.center();
    if (mode == 0) {  // a screen with a stroke on it
        p.drawRoundedRect(QRectF(c.x() - 11, c.y() - 9, 22, 15), 2, 2);
        p.drawLine(c + QPointF(-5, 9), c + QPointF(5, 9));
        p.drawLine(c + QPointF(-5, 1), c + QPointF(5, -5));
    } else if (mode == 1) {  // a filled board
        p.setBrush(QColor("#fdf3d7"));
        p.drawRect(QRectF(c.x() - 11, c.y() - 9, 22, 18));
        p.drawLine(c + QPointF(-6, 3), c + QPointF(6, -3));
    } else {  // a page with lines
        p.drawRect(QRectF(c.x() - 8, c.y() - 11, 16, 22));
        for (int y : {-5, 0, 5}) {
            p.drawLine(c + QPointF(-4, y), c + QPointF(4, y));
        }
    }
    p.restore();
}

inline const char *modeName(int mode) {
    static const char *names[] = {"Default", "Whiteboard", "PDF"};
    return names[qBound(0, mode, 2)];
}

// Says which mode you are in. Click it to open the settings panel.
class ModeBadge : public QWidget {
public:
    ModeBadge(QWidget *parent, std::function<void()> onClick)
        : QWidget(parent), clicked(onClick) {
        setCursor(Qt::PointingHandCursor);
        resize(124, 28);
    }

    void setMode(int next) {
        mode = next;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(238, 240, 244, 235));
        p.drawRoundedRect(rect(), 13, 13);
        drawModeIcon(p, QRectF(4, 1, 24, 24), mode);
        QFont font = p.font();
        font.setPixelSize(12);
        p.setFont(font);
        p.setPen(QColor(17, 17, 17));
        p.drawText(QRectF(32, 0, width() - 36, height()), Qt::AlignVCenter, modeName(mode));
        p.drawText(QRectF(0, 0, width() - 10, height()),
                   Qt::AlignVCenter | Qt::AlignRight, "▾");
    }

    void mousePressEvent(QMouseEvent *event) override {
        event->accept();
        clicked();
    }

private:
    std::function<void()> clicked;
    int mode = 0;
};

// The panel behind the gear button.
class BoardPanel : public QWidget {
public:
    BoardPanel(QWidget *parent, BoardStyle &style, std::function<void()> changed,
               std::function<void()> resize, std::function<void()> spread,
               std::function<void()> fit, std::function<void(int)> chooseMode)
        : QWidget(parent) {
        setCursor(Qt::ArrowCursor);
        setFixedWidth(290);
        setStyleSheet(
            "QLabel { color:#111; }"
            "QSlider::groove:horizontal { height:5px; background:#cbd0d8; border-radius:2px; }"
            "QSlider::sub-page:horizontal { background:#2f6fec; border-radius:2px; }"
            "QSlider::handle:horizontal { background:#2f6fec; width:16px; margin:-6px 0;"
            " border-radius:8px; }");
        auto *column = new QVBoxLayout(this);
        column->setContentsMargins(16, 12, 16, 12);
        column->setSpacing(6);
        column->addWidget(new QLabel("<b style='font-size:15px'>Settings</b>"));
        column->addWidget(new QLabel("Mode"));
        modes = addRow(column, 3, [&](int i) {
            return new Tile(QString("mode%1").arg(i), modeName(i),
                [i](QPainter &p, QRectF box, bool on) {
                    paintCard(p, box, on);
                    drawModeIcon(p, box, i);
                }, QSize(83, 58));
        });

        // Everything about the look of the whiteboard
        boardSection = new QWidget;
        auto *boardColumn = new QVBoxLayout(boardSection);
        boardColumn->setContentsMargins(0, 0, 0, 0);
        boardColumn->setSpacing(6);

        // Theme: coloured circles
        boardColumn->addWidget(new QLabel("Theme"));
        const char *themeNames[] = {"White", "Cream", "Blue", "Slate", "Black"};
        themes = addRow(boardColumn, 5, [&](int i) {
            return new Tile(QString("theme%1").arg(i), themeNames[i],
                [i](QPainter &p, QRectF box, bool on) {
                    qreal d = qMin(box.width(), box.height()) - 4;
                    QRectF circle(box.center().x() - d / 2, box.center().y() - d / 2, d, d);
                    p.setPen(QPen(on ? QColor("#2f6fec") : QColor("#c3c8d0"), on ? 3 : 1));
                    p.setBrush(themeColor(i));
                    p.drawEllipse(circle);
                }, QSize(48, 62));
        });

        opacity = addSlider(boardColumn, "Opacity", "%", 10, 100);
        spacing = addSlider(boardColumn, "Spacing", "px", 15, 80);

        // Style: little pictures of each pattern
        boardColumn->addWidget(new QLabel("Style"));
        const char *patternNames[] = {"Plain", "Dots", "Lines", "Grid", "Polka"};
        patterns = addRow(boardColumn, 5, [&](int i) {
            return new Tile(QString("pattern%1").arg(i), patternNames[i],
                [i](QPainter &p, QRectF box, bool on) { paintPattern(p, box, i, on); },
                QSize(48, 66));
        });

        column->addWidget(boardSection);

        pdfSection = new QWidget;
        auto *pdfColumn = new QVBoxLayout(pdfSection);
        pdfColumn->setContentsMargins(0, 4, 0, 0);
        pdfColumn->addWidget(new QLabel("<b>PDF session</b>"));
        const char *viewNames[] = {"Single", "Spread"};
        views = addRow(pdfColumn, 2, [&](int i) {
            return new Tile(QString("view%1").arg(i), viewNames[i],
                [i](QPainter &p, QRectF box, bool on) { paintPageView(p, box, i == 1, on); },
                QSize(127, 62));
        });
        auto *fitButton = linkButton("Fit frame to spread");
        pdfColumn->addWidget(fitButton);
        column->addWidget(pdfSection);
        resizeButton = linkButton("Resize frame");
        column->addWidget(resizeButton, 0, Qt::AlignLeft);
        for (int i = 0; i < modes.size(); ++i) {
            connect(modes[i], &QAbstractButton::clicked, this,
                    [chooseMode, i] { chooseMode(i); });
        }

        load(style);
        auto update = [this, &style, changed] {
            if (loading) {
                return;
            }
            style = {checkedIndex(themes), opacity->value(), spacing->value(),
                     checkedIndex(patterns)};
            changed();
        };
        for (Tile *tile : themes + patterns) {
            connect(tile, &QAbstractButton::clicked, this, update);
        }
        connect(opacity, &QSlider::valueChanged, this, update);
        connect(spacing, &QSlider::valueChanged, this, update);
        for (int i = 0; i < views.size(); ++i) {
            connect(views[i], &QAbstractButton::clicked, this, [this, spread, i] {
                if ((i == 1) != isSpread) {
                    spread();
                }
            });
        }
        connect(fitButton, &QPushButton::clicked, this, fit);
        connect(resizeButton, &QPushButton::clicked, this, resize);
        adjustSize();
    }

    void load(const BoardStyle &style) {
        loading = true;
        themes[style.theme]->setChecked(true);
        patterns[style.pattern]->setChecked(true);
        opacity->setValue(style.opacity);
        spacing->setValue(style.spacing);
        loading = false;
    }

    // Shows only the choices that make sense in this mode.
    void setMode(int mode, bool spread) {
        isSpread = spread;
        modes[mode]->setChecked(true);
        pdfSection->setVisible(mode == 2);
        views[spread ? 1 : 0]->setChecked(true);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#c3c8d0"), 1));
        p.setBrush(QColor("#eef0f4"));
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
    }

    // Keeps clicks on the panel from drawing on the board behind it.
    void mousePressEvent(QMouseEvent *event) override { event->accept(); }

private:
    QVector<Tile *> themes, patterns, views, modes;
    QSlider *opacity, *spacing;
    QWidget *boardSection, *pdfSection;
    QPushButton *resizeButton;
    bool loading = false;
    bool isSpread = true;

    template <typename Make>
    static QVector<Tile *> addRow(QVBoxLayout *column, int count, Make make) {
        auto *row = new QWidget;  // its own parent, so choices are exclusive per row
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(4);
        QVector<Tile *> tiles;
        for (int i = 0; i < count; ++i) {
            tiles.append(make(i));
            layout->addWidget(tiles.last());
        }
        column->addWidget(row);
        return tiles;
    }

    static int checkedIndex(const QVector<Tile *> &tiles) {
        for (int i = 0; i < tiles.size(); ++i) {
            if (tiles[i]->isChecked()) {
                return i;
            }
        }
        return 0;
    }

    static QSlider *addSlider(QVBoxLayout *column, const QString &name,
                              const QString &unit, int low, int high) {
        auto *heading = new QHBoxLayout;
        auto *value = new QLabel;
        heading->addWidget(new QLabel(name));
        heading->addStretch();
        heading->addWidget(value);
        column->addLayout(heading);
        auto *slider = new QSlider(Qt::Horizontal);
        slider->setFocusPolicy(Qt::NoFocus);
        connect(slider, &QSlider::valueChanged, value,
                [value, unit](int v) { value->setText(QString::number(v) + unit); });
        slider->setRange(low, high);
        value->setText(QString::number(slider->value()) + unit);
        column->addWidget(slider);
        return slider;
    }

    static QPushButton *linkButton(const QString &text) {
        auto *button = new QPushButton(text);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet("QPushButton { color:#2f6fec; border:none; background:none;"
                              " padding:4px 0; text-decoration:underline; }");
        return button;
    }

    static void paintCard(QPainter &p, QRectF box, bool on) {
        p.setPen(QPen(on ? QColor("#2f6fec") : QColor("#c3c8d0"), on ? 2.5 : 1));
        p.setBrush(Qt::white);
        p.drawRoundedRect(box, 7, 7);
    }

    static void paintPattern(QPainter &p, QRectF box, int pattern, bool on) {
        paintCard(p, box, on);
        QRectF in = box.adjusted(9, 9, -9, -9);
        QColor mark("#6b7280");
        p.setPen(QPen(mark, 1));
        p.setBrush(mark);
        for (int i = 0; i < 3; ++i) {
            qreal y = in.top() + in.height() * i / 2;
            qreal x = in.left() + in.width() * i / 2;
            if (pattern == 2 || pattern == 3) {
                p.drawLine(QPointF(in.left(), y), QPointF(in.right(), y));
            }
            if (pattern == 3) {
                p.drawLine(QPointF(x, in.top()), QPointF(x, in.bottom()));
            }
            for (int j = 0; j < 3; ++j) {
                qreal dotX = in.left() + in.width() * j / 2;
                if (pattern == 1) {
                    p.drawEllipse(QPointF(dotX, y), 1.2, 1.2);
                } else if (pattern == 4 && !(i == 1 && j == 2)) {
                    p.drawEllipse(QPointF(dotX + (i == 1 ? in.width() / 4 : 0), y), 3, 3);
                }
            }
        }
    }

    static void paintPageView(QPainter &p, QRectF box, bool two, bool on) {
        paintCard(p, box, on);
        p.setPen(QPen(QColor("#374151"), 1.5));
        p.setBrush(Qt::NoBrush);
        QPointF c = box.center();
        if (two) {
            p.drawRect(QRectF(c.x() - 18, c.y() - 12, 18, 24));
            p.drawRect(QRectF(c.x(), c.y() - 12, 18, 24));
        } else {
            p.drawRect(QRectF(c.x() - 9, c.y() - 12, 18, 24));
        }
    }
};

// Name, zoom and saved state at the bottom of the frame.
class SessionBar : public QFrame {
public:
    SessionBar(QWidget *parent, std::function<void()> previous,
               std::function<void()> next, std::function<void()> save,
               std::function<void()> close)
        : QFrame(parent) {
        setStyleSheet("QFrame { background:#2b3142; border-radius:14px; }"
                      "QLabel, QPushButton { color:white; border:none; padding:2px 6px; }");
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(10, 3, 10, 3);
        label = new QLabel;
        back = new QPushButton("◀");
        forward = new QPushButton("▶");
        for (QPushButton *b : {back, forward}) {
            b->setFocusPolicy(Qt::NoFocus);
        }
        auto *saveButton = new QPushButton("Save…");
        saveButton->setObjectName("save");
        saveButton->setFocusPolicy(Qt::NoFocus);
        saveButton->setStyleSheet("background:#2f6fec; border-radius:9px; padding:3px 10px;");
        row->addWidget(label);
        row->addWidget(back);
        row->addWidget(forward);
        row->addWidget(saveButton);
        auto *closeButton = new QPushButton("✕ Close");
        closeButton->setObjectName("close");
        closeButton->setFocusPolicy(Qt::NoFocus);
        row->addWidget(closeButton);
        connect(closeButton, &QPushButton::clicked, this, close);
        connect(saveButton, &QPushButton::clicked, this, save);
        connect(back, &QPushButton::clicked, this, previous);
        connect(forward, &QPushButton::clicked, this, next);
    }

    void setText(const QString &text, bool arrows) {
        label->setText(text);
        back->setVisible(arrows);
        forward->setVisible(arrows);
        adjustSize();
    }

protected:
    void mousePressEvent(QMouseEvent *event) override { event->accept(); }

private:
    QLabel *label;
    QPushButton *back, *forward;
};

// Cmd+, settings. Returns true if the user pressed OK.
inline bool editSettings(AppSettings &s) {
    QDialog dialog;
    dialog.setWindowTitle("InkDesk settings");
    auto *form = new QFormLayout(&dialog);
    // Click a box and press the new keys.
    auto keyBox = [](const QString &keys) {
        auto *box = new QKeySequenceEdit(QKeySequence(keys));
        box->setMaximumSequenceLength(1);
        return box;
    };
    auto *showKey = keyBox(s.showKey);
    auto *sheetKey = keyBox(s.sheetKey);
    form->addRow("Show / hide InkDesk", showKey);
    form->addRow("Show / hide board or background", sheetKey);
    auto *depth = new QSpinBox;
    depth->setRange(1, 100);
    depth->setValue(s.undoDepth);
    auto *folder = new QLineEdit(s.folder);
    auto *smoothing = new QComboBox;
    smoothing->addItems({"Low", "Medium", "High"});
    smoothing->setCurrentIndex(s.smoothing);
    auto *vertical = new QCheckBox("Vertical toolbar");
    vertical->setChecked(s.verticalToolbar);
    form->addRow("Undo depth", depth);
    form->addRow("Default folder", folder);
    form->addRow("Pen smoothing", smoothing);
    form->addRow(vertical);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    s = {depth->value(), folder->text(),
         smoothing->currentIndex(), vertical->isChecked(),
         showKey->keySequence().toString(), sheetKey->keySequence().toString()};
    return true;
}

#pragma once

#include "panels.h"

#include <QGridLayout>

// Size, colour and texture of the tool in your hand (Cmd+T).
class ToolPanel : public QWidget {
public:
    ToolPanel(QWidget *parent, std::function<void(int)> sizeChanged,
              std::function<void(int)> colorChosen,
              std::function<void(int)> textureChosen)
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

        title = new QLabel;
        column->addWidget(title);
        sizeLabel = new QLabel;
        column->addWidget(sizeLabel);
        slider = new QSlider(Qt::Horizontal);
        slider->setObjectName("size");
        slider->setFocusPolicy(Qt::NoFocus);
        slider->setRange(1, int(maxSize));
        column->addWidget(slider);

        colorSection = new QWidget;
        auto *colorRow = new QHBoxLayout(colorSection);
        colorRow->setContentsMargins(0, 0, 0, 0);
        colorRow->setSpacing(2);
        for (int i = 0; i < inkColorCount; ++i) {
            auto *tile = new Tile(QString("color%1").arg(i), "",
                [i](QPainter &p, QRectF box, bool on) {
                    QBrush fill = inkBrush(i);
                    if (i >= 8) {  // show the whole gradient in the small circle
                        QLinearGradient small(box.topLeft(), box.bottomRight());
                        small.setStops(fill.gradient()->stops());
                        fill = small;
                    }
                    p.setPen(QPen(on ? QColor("#2f6fec") : QColor("#9ca3af"), on ? 3 : 1));
                    p.setBrush(fill);
                    p.drawEllipse(box.adjusted(1, 1, -1, -1));
                }, QSize(23, 23));
            colors.append(tile);
            colorRow->addWidget(tile);
            connect(tile, &QAbstractButton::clicked, this, [colorChosen, i] { colorChosen(i); });
        }
        column->addWidget(colorSection);

        textureSection = new QWidget;
        auto *textureRow = new QHBoxLayout(textureSection);
        textureRow->setContentsMargins(0, 0, 0, 0);
        textureRow->setSpacing(4);
        const char *names[] = {"Smooth", "Grain", "Dashed", "Dotted"};
        for (int i = 0; i < textureCount; ++i) {
            auto *tile = new Tile(QString("texture%1").arg(i), names[i],
                [i](QPainter &p, QRectF box, bool on) {
                    p.setPen(QPen(on ? QColor("#2f6fec") : QColor("#c3c8d0"), on ? 2.5 : 1));
                    p.setBrush(Qt::white);
                    p.drawRoundedRect(box, 7, 7);
                    Action sample;  // drawn exactly like real ink
                    sample.tool = Tool::Pen;
                    sample.color = 1;
                    sample.size = 6;
                    sample.texture = i;
                    qreal y = box.center().y();
                    sample.points = {{{box.left() + 10, y}, 1}, {{box.right() - 10, y}, 1}};
                    drawAction(p, sample);
                }, QSize(62, 52));
            textures.append(tile);
            textureRow->addWidget(tile);
            connect(tile, &QAbstractButton::clicked, this, [textureChosen, i] { textureChosen(i); });
        }
        column->addWidget(textureSection);
        connect(slider, &QSlider::valueChanged, this, [this, sizeChanged](int value) {
            if (!loading) {
                sizeChanged(value);
            }
        });
    }

    // Shows the choices of the current tool.
    void load(Tool tool, qreal size, int color, int texture) {
        loading = true;
        bool eraser = tool == Tool::Eraser;
        bool pens = tool == Tool::Brush || tool == Tool::Pen || tool == Tool::Pencil ||
                    tool == Tool::FadePen;
        title->setText(QString("<b style='font-size:15px'>%1</b>").arg(toolName(tool)));
        slider->setValue(int(size));
        sizeLabel->setText(QString("Size  %1 px").arg(qRound(strokeWidth(tool, size))));
        colorSection->setVisible(!eraser && tool != Tool::Laser && tool != Tool::Select);
        textureSection->setVisible(pens);
        colors[color]->setChecked(true);
        textures[texture]->setChecked(true);
        // The brush is drawn in tiny pieces, so dashes would not show.
        textures[2]->setVisible(tool != Tool::Brush);
        textures[3]->setVisible(tool != Tool::Brush);
        loading = false;
    }

    static QString toolName(Tool tool) {
        static const char *names[] = {"Brush", "Pen", "Pencil", "Fade pen", "Arrow",
                                      "Thin arrow", "Rectangle", "Diamond", "Oval",
                                      "Number stamp", "Text", "Highlighter", "Laser",
                                      "Eraser", "Select", "Picture"};
        return names[int(tool)];
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#c3c8d0"), 1));
        p.setBrush(QColor("#eef0f4"));
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
    }

    // Keeps clicks on the panel from drawing behind it.
    void mousePressEvent(QMouseEvent *event) override { event->accept(); }

private:
    QLabel *title, *sizeLabel;
    QSlider *slider;
    QWidget *colorSection, *textureSection;
    QVector<Tile *> colors, textures;
    bool loading = false;
};

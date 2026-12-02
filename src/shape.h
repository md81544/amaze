#pragma once

#include <QPointF>

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace marengo {
namespace amaze {

struct ShapeLine {
    double x0;
    double y0;
    double x1;
    double y1;
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
    int lineThickness;
};

class Shape {
public:
    struct Contact {
        QPointF point; // where the shapes touch
        QPointF normal; // unit vector, pointing away from the other shape
    };

    Shape();
    virtual ~Shape();
    void addShapeLine(ShapeLine sl);
    void setColour(uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    // Sets the colour of every line already added, as well as later ones
    void recolour(uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void addLine(double x0, double y0, double x1, double y1, uint8_t thickness = 1);
    double getWidth() const;
    double getHeight() const;
    void setPos(double x, double y);
    double getPosX() const;
    double getPosY() const;
    bool isVisible() const;
    void setVisible(bool b);
    double getScale() const;
    void rotate(double rotationDelta);
    void resize(double scale);
    void makeFromText(
        const std::string& s,
        uint8_t r,
        uint8_t g,
        uint8_t b,
        uint8_t a,
        int lineThickness);
    void clear();
    bool intersectCheck(std::shared_ptr<Shape>) const;
    // Whether any of this shape's lines touches the line segment from a to b
    bool touchesSegment(QPointF a, QPointF b) const;
    // If this shape touches the other one, returns where, and the direction
    // pushing this shape away from the other one (i.e. to bounce in). Returns
    // nullopt if not touching, or if the directions of the touched lines
    // cancel out. Assumes this shape's lines form closed outline(s).
    std::optional<Contact> contact(const std::shared_ptr<Shape>& other) const;
    const std::vector<ShapeLine>& getVec() const;
    void setPosFromCentre();

protected:
    std::vector<ShapeLine> m_shapeLines;
    double m_width { 0.0 };
    double m_height { 0.0 };
    double m_x { 0.0 };
    double m_y { 0.0 };
    double m_scale { 1.0 };
    int m_rotation { 0 };
    int m_previousRotation { 0 };
    bool m_isVisible { true };
    double m_minX { std::numeric_limits<double>::max() };
    double m_minY { std::numeric_limits<double>::max() };
    double m_maxX { std::numeric_limits<double>::lowest() };
    double m_maxY { std::numeric_limits<double>::lowest() };
    // default colours for addLine:
    uint8_t m_r { 255 };
    uint8_t m_g { 255 };
    uint8_t m_b { 255 };
    uint8_t m_a { 255 };
    void updateShapeSize(double x0, double y0, double x1, double y1);
};

} // namespace amaze
} // namespace marengo

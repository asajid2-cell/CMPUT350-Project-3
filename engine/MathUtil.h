#ifndef MATHUTIL_H
#define MATHUTIL_H

#include <cassert>
#include <iostream>
#include <cmath>


namespace ECSEngine {
static inline float SquareFloat(const float& f) { return f * f; }
struct Point2D {
    float x, y;
    Point2D(float x = 0, float y = 0) : x(x), y(y) {}

    inline double DistanceSquared(const Point2D& other) const {
        return SquareFloat(x - other.x) + SquareFloat(y - other.y);
    }

    double Distance(const Point2D& other) const {
        return sqrt(DistanceSquared(other));
    }
    Point2D operator+(const Point2D& other) const { return Point2D(x + other.x, y + other.y); }
    Point2D operator+(const float& other) const { return Point2D(x + other, y + other); }
    Point2D operator-(const Point2D& other) const { return Point2D(x - other.x, y - other.y); }
    Point2D operator-(const float& other) const { return Point2D(x - other, y - other); }
    Point2D operator*(const float& scalar) const { return Point2D(x * scalar, y * scalar); }
    Point2D& operator+=(const float& scalar) {
        x += scalar;
        y += scalar;
        return *this;
    }
    Point2D& operator+=(const Point2D& other) {
        x += other.x;
        y += other.y;
        return *this;
    }
    Point2D& operator-=(const Point2D& other) {
        x -= other.x;
        y -= other.y;
        return *this;
    }
    bool operator==(const Point2D& other) const { return (x == other.x && y == other.y); }
    Point2D& operator*=(const int& scalar) {
        x *= scalar;
        y *= scalar;
        return *this;
    }
    Point2D& operator/=(
        float scalar) {  // int gets truncated and results in zeros/infinities, so we use float
        x /= scalar;
        y /= scalar;
        return *this;
    }

    // Returns this point divided by non-zero f.
    inline Point2D operator/(const float& f) const {
        assert(f != 0.0f);
        return {x / f, y / f};
    }
    float operator*(const Point2D& other) const { return (x * other.x) + (y * other.y); }

    Point2D operator/(const Point2D& other) const { return {(x / other.x) ,(y / other.y)}; }

    float Dot(Point2D b) const { return (*this) * b; }
    float Cross(Point2D b) const {  // spec lists the member form, so the static forwards here
        return (x * b.y) - (y * b.x);
    }
    static float Dot(Point2D a, Point2D b) {  // not needed until 1b
        return a * b;
    }
    static float Cross(Point2D a, Point2D b) {  // not needed until 1b
        return a.Cross(b);
    }

    void Normalize() {
        // Normalizes this vector to unit length
        float lengthsquared = ((Dot(*this)));
        if (lengthsquared != 0.0f) {
            float inverse = 1 / sqrt(lengthsquared);
            x *= inverse;
            y *= inverse;
        }
        // We use the idea from quake by finding the squared length, checking for the zero edge
        // case, then using the inverse once to find the scale factor needed to normalize both x and
        // y
    }
};

// The same type, named for when the value is a direction or offset instead of a position
using Vector2D = Point2D;

[[maybe_unused]] static std::ostream& operator<<(std::ostream& os, const Point2D& p) {
    os << "(" << p.x << ", " << p.y << ")";  // Return os by reference not void so we can chain our
                                             // outputs since void breaks << chaining
    return os;
}

[[maybe_unused]] static Point2D operator*(float number, const Point2D& rhs) {
    return Point2D(rhs.x * number, rhs.y * number);
}


struct Rect {
    Point2D topLeft;
    float width, height;

    Rect(float left, float top, float width, float height)
        : topLeft(Point2D(left, top)), width(width), height(height) {}

    // float to match the spec, and so widths aren't truncated at the call site
    Rect(Point2D tl = {0, 0}, float w = 0, float h = 0) : topLeft(tl), width(w), height(h) {}

    // Creates bounding box around p1 and p2 with positive width/height
    Rect(Point2D p1, Point2D p2)
        : topLeft(std::min(p1.x, p2.x), std::min(p1.y, p2.y)),
          width(fabs(p1.x - p2.x)),
          height(fabs(p1.y - p2.y)) {}

    Rect(Point2D center, float radius)
        : topLeft(center.x - radius, center.y - radius), width(2 * radius), height(2 * radius) {}

    inline Point2D center() const {
        return {topLeft.x + 0.5f * width, topLeft.y + 0.5f * height};
    }

    Rect& operator|=(const Rect& other) {
        float left = topLeft.x;
        float top = topLeft.y;
        float right = topLeft.x + width;
        float bottom = topLeft.y + height;

        float otherleft = other.topLeft.x;
        float othertop = other.topLeft.y;
        float otherright = other.topLeft.x + other.width;
        float otherbottom = other.topLeft.y + other.height;

        float newleft = std::min(left, otherleft);
        float newtop = std::min(top, othertop);
        float newright = std::max(right, otherright);
        float newbottom = std::max(bottom, otherbottom);

        topLeft.x = newleft;
        topLeft.y = newtop;
        width = newright - topLeft.x;
        height = newbottom - topLeft.y;

        return *this;
    }
    Rect& operator|=(const Point2D& other) {
        // Same as above but we expand to include one point instead of a whole rectangle
        float left = topLeft.x;
        float top = topLeft.y;
        float right = topLeft.x + width;
        float bottom = topLeft.y + height;

        float newleft = std::min(left, other.x);
        float newtop = std::min(top, other.y);
        float newright = std::max(right, other.x);
        float newbottom = std::max(bottom, other.y);

        topLeft.x = newleft;
        topLeft.y = newtop;
        width = newright - topLeft.x;
        height = newbottom - topLeft.y;

        return (*this);
    }

    Rect& operator&=(const Rect& other) {
        // we calculate the shaded region of both rectangles overlap
        // for a &= b; we mutate a so that it becomes the intersection of a and b
        float left = topLeft.x;
        float top = topLeft.y;
        float right = topLeft.x + width;
        float bottom = topLeft.y + height;

        float otherleft = other.topLeft.x;
        float othertop = other.topLeft.y;
        float otherright = other.topLeft.x + other.width;
        float otherbottom = other.topLeft.y + other.height;

        float newleft = std::max(left, otherleft);
        float newtop = std::max(top, othertop);
        float newright = std::min(right, otherright);
        float newbottom = std::min(bottom, otherbottom);
        if (newright < newleft || newbottom < newtop) {
            width = 0;
            height = 0;
            return (*this);
        }
        topLeft.x = newleft;
        topLeft.y = newtop;
        width = newright - topLeft.x;
        height = newbottom - topLeft.y;

        return *this;
    }
    Rect& operator+=(const Point2D& other) {
        topLeft += other;  // changing the offset
        return *this;
    }
    Rect operator+(const Point2D& other) const {
        auto newRect = *this;
        newRect += other;
        return newRect;
    }
    void Inset(int inset) {
        // Shrinks the Rectangle inward from every side by the same amount

        float left = topLeft.x;
        float top = topLeft.y;

        topLeft.x = left + inset;
        topLeft.y = top + inset;
        width = width - (2 * inset);
        height = height - (2 * inset);

        // This can return negative dimensions if inset is larger than 1/2 width or height.
        // Potential edge case to consider later.
    }
    bool IsInside(const Point2D& p) const {
        // Returns True if a box is inside another box else false
        return (p.x >= topLeft.x && p.x <= topLeft.x + width && p.y >= topLeft.y &&
                p.y <= topLeft.y + height);
    }
};

[[maybe_unused]] static std::ostream& operator<<(std::ostream& os, const Rect& r) {
    os << "Rect(" << r.topLeft << ", " << r.width << ", " << r.height << ")";
    return os;
}



}  // namespace ECSEngine

#endif  // MATHUTIL_H

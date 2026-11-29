#include <algorithm>
#include <cmath>
#include <cstdio>

#include "msdfgen.h"

using namespace msdfgen;

int main() {
    Shape drop;
    drop.addContour().addEdge(EdgeHolder(Point2(3, 2), Point2(2, 10), Point2(11, 7), Point2(3, 2)));
    edgeColoringSimple(drop, .4, 3);
    if (drop.contours[0].edges.size() != 3 ||
        drop.contours[0].edges[0]->color == drop.contours[0].edges[2]->color ||
        drop.contours[0].edges[1]->color != WHITE)
        return 1;

    Shape ring;
    Contour &outer = ring.addContour();
    outer.addEdge(EdgeHolder(Point2(1, 1), Point2(1, 13)));
    outer.addEdge(EdgeHolder(Point2(1, 13), Point2(13, 13)));
    outer.addEdge(EdgeHolder(Point2(13, 13), Point2(13, 1)));
    outer.addEdge(EdgeHolder(Point2(13, 1), Point2(1, 1)));
    Contour &hole = ring.addContour();
    hole.addEdge(EdgeHolder(Point2(5, 5), Point2(9, 5)));
    hole.addEdge(EdgeHolder(Point2(9, 5), Point2(9, 9)));
    hole.addEdge(EdgeHolder(Point2(9, 9), Point2(5, 9)));
    hole.addEdge(EdgeHolder(Point2(5, 9), Point2(5, 5)));
    edgeColoringSimple(ring, .4, 3);

    Bitmap<float, 4> image(14, 14);
    Bitmap<float, 1> scalar(14, 14);
    const Projection projection(Vector2(1, 1), Vector2(0, 0));
    const Range range(4);
    generateMTSDF(image, ring, projection, range);
    generateSDF(scalar, ring, projection, range);
    if (!(image(3, 7)[3] > .5f && image(6, 7)[3] < .5f && image(0, 7)[3] < .5f))
        return 2;
    for (int y = 0; y < 14; ++y) {
        for (int x = 0; x < 14; ++x) {
            const float *pixel = image(x, y);
            if (!(std::isfinite(pixel[0]) && std::isfinite(pixel[1]) && std::isfinite(pixel[2])) ||
                std::fabs(pixel[3]-*scalar(x, y)) > 1e-6f)
                return 3;
        }
    }
    std::puts("BASELINE teardrop=3 hole-sign=correct alpha-vs-sdf=196");
}

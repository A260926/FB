/*************************************************************************/
/* SVG export for centerline results.                                     */
/*************************************************************************/

#include "centerline_svg.h"

#include <cmath>
#include <fstream>
#include <sstream>

namespace cl {

namespace {

std::string num(double v) {
  std::ostringstream os;
  os.setf(std::ios::fixed);
  os.precision(3);
  // Avoid printing "-0.000".
  if (std::fabs(v) < 0.0005) v = 0.0;
  os << v;
  return os.str();
}

std::string escapeText(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (char ch : s) {
    switch (ch) {
      case '&':
        out += "&amp;";
        break;
      case '<':
        out += "&lt;";
        break;
      case '>':
        out += "&gt;";
        break;
      case '"':
        out += "&quot;";
        break;
      default:
        out.push_back(ch);
    }
  }
  return out;
}

}  // namespace

std::string centerlineSvg(const CenterlineResult& r, const SvgOptions& opt) {
  std::ostringstream svg;
  if (!r.ok() || r.polygon.size() < 3) {
    svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"400\" "
           "height=\"200\"><text x=\"10\" y=\"20\">no centerline result</text>"
           "</svg>";
    return svg.str();
  }

  double minX = r.polygon[0].x, maxX = r.polygon[0].x;
  double minY = r.polygon[0].y, maxY = r.polygon[0].y;
  for (const Vec2& p : r.polygon) {
    minX = std::min(minX, p.x);
    maxX = std::max(maxX, p.x);
    minY = std::min(minY, p.y);
    maxY = std::max(maxY, p.y);
  }
  double dx = std::max(maxX - minX, 1e-12);
  double dy = std::max(maxY - minY, 1e-12);

  double W = opt.widthPx > 0.0 ? opt.widthPx : 960.0;
  double margin = opt.marginPx;
  double scale = std::min((W - 2.0 * margin) / dx,
                          (W - 2.0 * margin) / dy);
  // Derive height from the scaled content plus margins.
  double H = dy * scale + 2.0 * margin;
  if (H < 200.0) H = 200.0;

  auto sx = [&](double x) { return margin + (x - minX) * scale; };
  auto sy = [&](double y) { return H - margin - (y - minY) * scale; };

  svg << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
  svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << num(W)
      << "\" height=\"" << num(H) << "\" viewBox=\"0 0 " << num(W) << " "
      << num(H) << "\" font-family=\"Helvetica, Arial, sans-serif\">\n";
  svg << "  <rect x=\"0\" y=\"0\" width=\"" << num(W) << "\" height=\""
      << num(H) << "\" fill=\"" << opt.background << "\"/>\n";

  if (!opt.title.empty()) {
    svg << "  <text x=\"" << num(margin) << "\" y=\""
        << num(28.0) << "\" font-size=\"20\" font-weight=\"600\" fill=\"#222\">"
        << escapeText(opt.title) << "</text>\n";
  }

  // Original polygon outline (the only contour used by the computation).
  if (opt.drawPolygon) {
    svg << "  <path d=\"M ";
    for (int i = 0; i < static_cast<int>(r.polygon.size()); ++i) {
      const Vec2& p = r.polygon[i];
      if (i) svg << " L ";
      svg << num(sx(p.x)) << " " << num(sy(p.y));
    }
    svg << " Z\" fill=\"" << opt.polygonFill << "\" stroke=\""
        << opt.polygonStroke << "\" stroke-width=\""
        << num(opt.polygonStrokeWidth) << "\" stroke-linejoin=\"round\"/>\n";
  }

  // Centerline arcs: exact paths (L for lines, Q for parabolas).
  if (opt.drawArcs) {
    for (const Arc& a : r.arcs) {
      Vec2 p0 = a.pointAtT(a.tMin);
      Vec2 p1 = a.pointAtT(a.tMax);
      std::string stroke =
          (a.kind == CurveKind::Parabola ? opt.parabolaStroke
                                         : opt.lineStroke);
      svg << "  <path d=\"M " << num(sx(p0.x)) << " " << num(sy(p0.y));
      if (a.kind == CurveKind::Line ||
          (a.q2.x == 0.0 && a.q2.y == 0.0)) {
        svg << " L " << num(sx(p1.x)) << " " << num(sy(p1.y));
      } else {
        // Exact quadratic Bezier control point for Q(t) over [tMin,tMax].
        double tm = 0.5 * (a.tMin + a.tMax);
        Vec2 pm = a.pointAtT(tm);
        Vec2 c = pm * 2.0 - (p0 + p1) * 0.5;
        svg << " Q " << num(sx(c.x)) << " " << num(sy(c.y)) << " "
            << num(sx(p1.x)) << " " << num(sy(p1.y));
      }
      svg << "\" fill=\"none\" stroke=\"" << stroke << "\" stroke-width=\""
          << num(opt.arcStrokeWidth)
          << "\" stroke-linecap=\"round\" stroke-linejoin=\"round\"";
      svg << "/>\n";

      if (opt.drawFeatureLabels) {
        Vec2 mid = a.pointAt(0.5);
        std::ostringstream lbl;
        lbl << "a" << a.id << ":"
            << (a.featureA.kind == FeatureKind::EdgeInterior ? "E" : "V")
            << a.featureA.index << "+"
            << (a.featureB.kind == FeatureKind::EdgeInterior ? "E" : "V")
            << a.featureB.index;
        svg << "  <text x=\"" << num(sx(mid.x) + 6) << "\" y=\""
            << num(sy(mid.y) - 6) << "\" font-size=\"11\" fill=\"" << stroke
            << "\">" << escapeText(lbl.str()) << "</text>\n";
      }
    }
  }

  // Nodes (shared junctions / radius-zero convex corners).
  if (opt.drawNodes) {
    for (const Node& nd : r.nodes) {
      double rad = opt.nodeRadius * (nd.isBoundaryCorner ? 1.35 : 1.0);
      svg << "  <circle cx=\"" << num(sx(nd.position.x)) << "\" cy=\""
          << num(sy(nd.position.y)) << "\" r=\"" << num(rad) << "\" fill=\""
          << (nd.isBoundaryCorner ? opt.cornerFill : opt.junctionFill)
          << "\" stroke=\"#ffffff\" stroke-width=\"1.2\"/>\n";
      if (opt.drawNodeIds) {
        svg << "  <text x=\"" << num(sx(nd.position.x) + 7) << "\" y=\""
            << num(sy(nd.position.y) + 4) << "\" font-size=\"12\" fill=\"#111\">"
            << nd.id << (nd.isBoundaryCorner ? "*" : "") << "</text>\n";
      }
    }
  }

  svg << "</svg>\n";
  return svg.str();
}

bool writeCenterlineSvg(const std::string& path, const CenterlineResult& result,
                        const SvgOptions& options) {
  std::ofstream f(path.c_str(), std::ios::out | std::ios::trunc);
  if (!f.good()) return false;
  f << centerlineSvg(result, options);
  return f.good();
}

}  // namespace cl

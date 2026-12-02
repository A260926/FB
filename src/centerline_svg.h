/*************************************************************************/
/* SVG rendering for cl::CenterlineResult.                               */
/* Parabolic arcs are emitted as exact quadratic Bezier paths (no         */
/* tessellation); straight arcs are emitted as line segments.            */
/*************************************************************************/

#ifndef CL_CENTERLINE_SVG_H
#define CL_CENTERLINE_SVG_H

#include "centerline.h"

#include <string>

namespace cl {

struct SvgOptions {
  // Canvas width in pixels. If <= 0 it is derived from the bounding box
  // (about 900 px). Height follows the polygon aspect ratio.
  double widthPx = 0.0;
  double marginPx = 48.0;
  std::string title;

  bool drawPolygon = true;
  bool drawArcs = true;
  bool drawNodes = true;
  bool drawNodeIds = false;
  bool drawFeatureLabels = false;  // annotate arcs with their feature pair

  std::string background = "#ffffff";
  std::string polygonFill = "#f4f1e8";
  std::string polygonStroke = "#2b2b2b";
  double polygonStrokeWidth = 2.2;

  std::string lineStroke = "#c0392b";
  std::string parabolaStroke = "#1565c0";
  double arcStrokeWidth = 2.6;

  std::string junctionFill = "#b00020";
  std::string cornerFill = "#0b6e4f";
  double nodeRadius = 4.0;
};

// Produce an SVG document string for the result. The result must be Ok.
std::string centerlineSvg(const CenterlineResult& result,
                          const SvgOptions& options = SvgOptions());

// Write the SVG document to path. Returns false on file error / bad result.
bool writeCenterlineSvg(const std::string& path,
                         const CenterlineResult& result,
                         const SvgOptions& options = SvgOptions());

}  // namespace cl

#endif  // CL_CENTERLINE_SVG_H

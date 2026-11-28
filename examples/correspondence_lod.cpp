/********************************************************************************
*  This file is part of CinoLib                                                 *
*  Copyright(C) 2016: Marco Livesu                                              *
*                                                                               *
*  The MIT License                                                              *
*                                                                               *
*  Permission is hereby granted, free of charge, to any person obtaining a      *
*  copy of this software and associated documentation files (the "Software"),   *
*  to deal in the Software without restriction, including without limitation    *
*  the rights to use, copy, modify, merge, publish, distribute, sublicense,     *
*  and/or sell copies of the Software, and to permit persons to whom the        *
*  Software is furnished to do so, subject to the following conditions:         *
*                                                                               *
*  The above copyright notice and this permission notice shall be included in   *
*  all copies or substantial portions of the Software.                          *
*                                                                               *
*  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR   *
*  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,     *
*  FITNESS FOR A PARTICULAR PURPOSE AND NON INFRINGEMENT. IN NO EVENT SHALL THE *
*  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER       *
*  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING      *
*  FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS *
*  IN THE SOFTWARE.                                                             *
*********************************************************************************/
//
// correspondence_lod: builds a bent triangle patch, reduces it through two
// LODs with SurfaceCorrespondence and tracks a fixed set of painted points
// (expressed once on the original surface) across the levels.
//
// usage: correspondence_lod <output_dir>
//
#include <cinolib/surface_correspondence.h>
#include <cinolib/io/write_OBJ.h>

#include <cmath>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace cinolib;

namespace
{

Trimesh<> make_surface()
{
    const uint NX = 14, NY = 11;
    std::vector<vec3d> verts;
    std::vector<std::vector<uint>> polys;
    for(uint y=0;y<NY;++y)
    for(uint x=0;x<NX;++x)
    {
        double X = double(x)/double(NX-1);
        double Y = double(y)/double(NY-1);
        verts.emplace_back(X, Y, 0.35*std::sin(2.0*M_PI*X) + 0.15*Y*Y);
    }
    for(uint y=0;y+1<NY;++y)
    for(uint x=0;x+1<NX;++x)
    {
        uint a = x + NX*y;
        polys.push_back({a, a+1, a+NX+1});
        polys.push_back({a, a+NX+1, a+NX});
    }
    return Trimesh<>(verts, polys);
}

void save_obj(const std::string & path, const Trimesh<> & m)
{
    std::vector<double> xyz;
    xyz.reserve(3*m.num_verts());
    for(uint v=0; v<m.num_verts(); ++v)
    {
        xyz.push_back(m.vert(v).x());
        xyz.push_back(m.vert(v).y());
        xyz.push_back(m.vert(v).z());
    }
    std::vector<uint> tri, quad;
    for(uint f=0; f<m.num_polys(); ++f)
        for(uint v : m.poly_verts_id(f)) tri.push_back(v);
    write_OBJ(path.c_str(), xyz, tri, quad);
}

uint reduce_n(SurfaceCorrespondence & sc, uint steps)
{
    uint done = 0;
    for(uint guard=0; guard<100000 && done<steps; ++guard)
    {
        bool moved = false;
        for(uint e=0; e<sc.mesh().num_edges(); ++e)
        {
            if(sc.mesh().edge_is_incident_to_boundary(e)) continue;
            if(sc.collapse(e, 0.5)) { ++done; moved = true; break; }
        }
        if(!moved) break;
    }
    return done;
}

}

int main(int argc, char ** argv)
{
    if(argc != 2)
    {
        std::cerr << "usage: " << argv[0] << " <output_dir>\n";
        return 1;
    }
    std::string dir = argv[1];
    while(!dir.empty() && dir.back() == '/') dir.pop_back();

    Trimesh<> source = make_surface();
    SurfaceCorrespondence sc(source);

    // fixed painted points: expressed once, on the original surface only.
    // Source faces are picked with a deterministic golden-ratio stride so the
    // points are spread over the whole patch rather than clustered at the
    // low-id corner where the first local collapses do not reach.
    struct Painted { uint face; double bary[3]; };
    std::vector<Painted> painted;
    const uint   N_PAINT   = 24;
    const double bary_sets[][3] =
    {
        {0.34, 0.33, 0.33},
        {0.60, 0.25, 0.15},
        {0.10, 0.80, 0.10},
        {0.50, 0.50, 0.00}, // on an edge
        {0.00, 0.00, 1.00}, // a vertex
        {0.25, 0.25, 0.50},
        {0.70, 0.20, 0.10},
        {0.20, 0.10, 0.70},
    };
    const double golden = 0.6180339887498949;
    uint pick = 0;
    for(uint i=0; i<N_PAINT; ++i)
    {
        uint face = uint(double(pick) * golden * double(sc.num_source_faces()))
                    % sc.num_source_faces();
        pick += 3;
        const double * b = bary_sets[i % (sizeof(bary_sets)/sizeof(bary_sets[0]))];
        painted.push_back({face, {b[0], b[1], b[2]}});
    }

    save_obj(dir + "/original.obj", source);

    uint level1 = reduce_n(sc, 12);
    if(level1 != 12) { std::cerr << "level 1 reduction stalled\n"; return 1; }
    save_obj(dir + "/level1.obj", sc.mesh());

    // queries at LOD 1, captured while level1 is the current mesh so the
    // dense face ids match level1.obj
    std::vector<SurfaceLocation> loc1;
    std::vector<vec3d>           point1;
    for(const Painted & q : painted)
    {
        SurfaceLocation l = sc.toCurrent(q.face, q.bary);
        loc1.push_back(l);
        point1.push_back(sc.mesh().poly_sample_at(l.face, l.bary));
    }

    uint level2 = reduce_n(sc, 10);
    if(level2 != 10) { std::cerr << "level 2 reduction stalled\n"; return 1; }
    save_obj(dir + "/level2.obj", sc.mesh());

    if(sc.mesh().num_polys() >= source.num_polys() - level1)
    {
        std::cerr << "LOD face counts did not decrease\n";
        return 1;
    }

    std::ofstream csv(dir + "/points.csv");
    if(!csv) { std::cerr << "cannot write points.csv\n"; return 1; }
    csv << "point_id,source_face,source_w0,source_w1,source_w2,"
           "level1_face,level1_w0,level1_w1,level1_w2,level1_x,level1_y,level1_z,"
           "level2_face,level2_w0,level2_w1,level2_w2,level2_x,level2_y,level2_z\n";

    for(uint i=0; i<painted.size(); ++i)
    {
        const Painted & q = painted[i];
        const SurfaceLocation & at1 = loc1[i];
        const vec3d & p1 = point1[i];

        SurfaceLocation at2 = sc.toCurrent(q.face, q.bary);
        vec3d p2 = sc.mesh().poly_sample_at(at2.face, at2.bary);

        csv << i << ","
            << q.face << "," << q.bary[0] << "," << q.bary[1] << "," << q.bary[2] << ","
            << at1.face << "," << at1.bary[0] << "," << at1.bary[1] << "," << at1.bary[2] << ","
            << p1.x() << "," << p1.y() << "," << p1.z() << ","
            << at2.face << "," << at2.bary[0] << "," << at2.bary[1] << "," << at2.bary[2] << ","
            << p2.x() << "," << p2.y() << "," << p2.z() << "\n";
    }

    std::cout << "original faces: " << source.num_polys()
              << ", level1 faces: " << source.num_polys() - 2*level1
              << ", level2 faces: " << sc.mesh().num_polys() << "\n";
    std::cout << "wrote " << dir << "/original.obj, level1.obj, level2.obj, points.csv\n";
    return 0;
}

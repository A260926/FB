// Sheet collapse example: remove the middle layer of a regular three-layer
// hexahedral grid, write the resulting two-cell mesh to an OVM file and read
// it back to verify the retained cells and the outer skin.

#include <iostream>
#include <string>

#include <OpenVolumeMesh/FileManager/FileManager.hh>
#include <OpenVolumeMesh/Unstable/Topology/SheetCollapse.hh>
#include <OpenVolumeMesh/Attribs/StatusAttrib.hh>

#include "../task_support/grid.hh"

using namespace OpenVolumeMesh;

int main(int argc, char** argv)
{
    if(argc != 2) {
        std::cerr << "usage: " << argv[0] << " <output.ovm>" << std::endl;
        return 2;
    }

    GeometricHexahedralMeshV3d mesh;
    task_grid(mesh, 3);

    const HalfEdgeHandle he = mesh.find_halfedge(VertexHandle(4), VertexHandle(8));
    if(!he.is_valid()) {
        std::cerr << "seed halfedge not found" << std::endl;
        return 3;
    }

    SheetCollapseResult result;
    if(!collapse_hex_sheet(mesh, mesh.edge_handle(he), result)) {
        std::cerr << "sheet collapse failed" << std::endl;
        return 4;
    }

    if(mesh.n_logical_cells() != 2 || task_internal_faces(mesh) != 1) {
        std::cerr << "unexpected post-collapse topology" << std::endl;
        return 5;
    }

    // The ASCII writer serializes every storage slot, including the
    // deferred-deleted ones, so compact before persisting.
    StatusAttrib status(mesh);
    status.garbage_collection(true);

    IO::FileManager io;
    if(!io.writeFile(argv[1], mesh)) {
        std::cerr << "writing " << argv[1] << " failed" << std::endl;
        return 6;
    }

    GeometricHexahedralMeshV3d readback;
    if(!io.readFile(argv[1], readback, true, true)) {
        std::cerr << "reading " << argv[1] << " failed" << std::endl;
        return 7;
    }
    if(readback.n_logical_cells() != 2 || task_internal_faces(readback) != 1) {
        std::cerr << "round-trip topology mismatch" << std::endl;
        return 8;
    }

    unsigned boundary_faces = 0;
    for (const auto fh : readback.faces()) {
        if(readback.is_boundary(fh)) ++boundary_faces;
    }
    if(boundary_faces != 10) {   // two glued hexes: 12 outer quads - 2 caps
        std::cerr << "unexpected outer skin size: " << boundary_faces << std::endl;
        return 9;
    }

    std::cout << "EXAMPLE collapsed cells=" << mesh.n_logical_cells()
              << " shared_faces=" << task_internal_faces(mesh)
              << " outer_skin=" << boundary_faces << std::endl;
    return 0;
}

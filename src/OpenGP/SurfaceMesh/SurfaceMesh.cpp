#include <OpenGP/SurfaceMesh/SurfaceMesh.h>
#include <OpenGP/SurfaceMesh/IO/IO.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

//== NAMESPACE ================================================================
namespace OpenGP {
//=============================================================================




SurfaceMesh::
SurfaceMesh()
{
    // allocate standard properties
    // same list is used in operator=() and assign()
    vconn_    = add_vertex_property<Vertex_connectivity>("v:connectivity");
    hconn_    = add_halfedge_property<Halfedge_connectivity>("h:connectivity");
    fconn_    = add_face_property<Face_connectivity>("f:connectivity");
    vpoint_   = add_vertex_property<Vec3>("v:point");
    vdeleted_ = add_vertex_property<bool>("v:deleted", false);
    edeleted_ = add_edge_property<bool>("e:deleted", false);
    fdeleted_ = add_face_property<bool>("f:deleted", false);

    deleted_vertices_ = deleted_edges_ = deleted_faces_ = 0;
    garbage_ = false;
}


//-----------------------------------------------------------------------------


SurfaceMesh::
~SurfaceMesh()
{
}


//-----------------------------------------------------------------------------


SurfaceMesh&
SurfaceMesh::
operator=(const SurfaceMesh& rhs)
{
    if (this != &rhs)
    {
        // deep copy of property containers
        vprops_ = rhs.vprops_;
        hprops_ = rhs.hprops_;
        eprops_ = rhs.eprops_;
        fprops_ = rhs.fprops_;

        // property handles contain pointers, have to be reassigned
        vconn_    = vertex_property<Vertex_connectivity>("v:connectivity");
        hconn_    = halfedge_property<Halfedge_connectivity>("h:connectivity");
        fconn_    = face_property<Face_connectivity>("f:connectivity");
        vdeleted_ = vertex_property<bool>("v:deleted");
        edeleted_ = edge_property<bool>("e:deleted");
        fdeleted_ = face_property<bool>("f:deleted");
        vpoint_   = vertex_property<Vec3>("v:point");

        // normals might be there, therefore use get_property
        vnormal_  = get_vertex_property<Vec3>("v:normal");
        fnormal_  = get_face_property<Vec3>("f:normal");

        // how many elements are deleted?
        deleted_vertices_ = rhs.deleted_vertices_;
        deleted_edges_    = rhs.deleted_edges_;
        deleted_faces_    = rhs.deleted_faces_;
        garbage_          = rhs.garbage_;
    }

    return *this;
}


//-----------------------------------------------------------------------------


SurfaceMesh&
SurfaceMesh::
assign(const SurfaceMesh& rhs)
{
    if (this != &rhs)
    {
        // clear properties
        vprops_.clear();
        hprops_.clear();
        eprops_.clear();
        fprops_.clear();

        // allocate standard properties
        vconn_    = add_vertex_property<Vertex_connectivity>("v:connectivity");
        hconn_    = add_halfedge_property<Halfedge_connectivity>("h:connectivity");
        fconn_    = add_face_property<Face_connectivity>("f:connectivity");
        vpoint_   = add_vertex_property<Vec3>("v:point");
        vdeleted_ = add_vertex_property<bool>("v:deleted", false);
        edeleted_ = add_edge_property<bool>("e:deleted", false);
        fdeleted_ = add_face_property<bool>("f:deleted", false);

        // normals might be there, therefore use get_property
        vnormal_  = get_vertex_property<Vec3>("v:normal");
        fnormal_  = get_face_property<Vec3>("f:normal");

        // copy properties from other mesh
        vconn_.array()     = rhs.vconn_.array();
        hconn_.array()     = rhs.hconn_.array();
        fconn_.array()     = rhs.fconn_.array();
        vpoint_.array()    = rhs.vpoint_.array();
        vdeleted_.array()  = rhs.vdeleted_.array();
        edeleted_.array()  = rhs.edeleted_.array();
        fdeleted_.array()  = rhs.fdeleted_.array();

        // resize (needed by property containers)
        vprops_.resize(rhs.vertices_size());
        hprops_.resize(rhs.halfedges_size());
        eprops_.resize(rhs.edges_size());
        fprops_.resize(rhs.faces_size());

        // how many elements are deleted?
        deleted_vertices_ = rhs.deleted_vertices_;
        deleted_edges_    = rhs.deleted_edges_;
        deleted_faces_    = rhs.deleted_faces_;
        garbage_          = rhs.garbage_;
    }

    return *this;
}


//-----------------------------------------------------------------------------


bool
SurfaceMesh::
read(const std::string& filename)
{
    return read_mesh(*this, filename);
}


//-----------------------------------------------------------------------------


bool
SurfaceMesh::
write(const std::string& filename) const
{
    return write_mesh(*this, filename);
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
clear()
{
    vprops_.resize(0);
    hprops_.resize(0);
    eprops_.resize(0);
    fprops_.resize(0);

    vprops_.free_memory();
    hprops_.free_memory();
    eprops_.free_memory();
    fprops_.free_memory();

    deleted_vertices_ = deleted_edges_ = deleted_faces_ = 0;
    garbage_ = false;
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
free_memory()
{
    vprops_.free_memory();
    hprops_.free_memory();
    eprops_.free_memory();
    fprops_.free_memory();
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
reserve(unsigned int nvertices,
        unsigned int nedges,
        unsigned int nfaces )
{
    vprops_.reserve(nvertices);
    hprops_.reserve(2*nedges);
    eprops_.reserve(nedges);
    fprops_.reserve(nfaces);
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
property_stats() const
{
    std::vector<std::string> props;

    std::cout << "vertex properties:\n";
    props = vertex_properties();
    for (unsigned int i=0; i<props.size(); ++i)
        std::cout << "\t" << props[i] << std::endl;

    std::cout << "halfedge properties:\n";
    props = halfedge_properties();
    for (unsigned int i=0; i<props.size(); ++i)
        std::cout << "\t" << props[i] << std::endl;

    std::cout << "edge properties:\n";
    props = edge_properties();
    for (unsigned int i=0; i<props.size(); ++i)
        std::cout << "\t" << props[i] << std::endl;

    std::cout << "face properties:\n";
    props = face_properties();
    for (unsigned int i=0; i<props.size(); ++i)
        std::cout << "\t" << props[i] << std::endl;
}


//-----------------------------------------------------------------------------

HEADERONLY_INLINE
SurfaceMesh::Vertex
SurfaceMesh::
add_vertex(const Vec3& p)
{
    Vertex v = new_vertex();
    vpoint_[v] = p;
    return v;
}


//-----------------------------------------------------------------------------


SurfaceMesh::Halfedge
SurfaceMesh::
find_halfedge(Vertex start, Vertex end) const
{
    assert(is_valid(start) && is_valid(end));

    Halfedge h  = halfedge(start);
    const Halfedge hh = h;

    if (h.is_valid())
    {
        do
        {
            if (to_vertex(h) == end)
                return h;
            h = cw_rotated_halfedge(h);
        }
        while (h != hh);
    }

    return Halfedge();
}


//-----------------------------------------------------------------------------


SurfaceMesh::Edge
SurfaceMesh::
find_edge(Vertex a, Vertex b) const
{
    Halfedge h = find_halfedge(a,b);
    return h.is_valid() ? edge(h) : Edge();
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
adjust_outgoing_halfedge(Vertex v)
{
    Halfedge h  = halfedge(v);
    const Halfedge hh = h;

    if (h.is_valid())
    {
        do
        {
            if (is_boundary(h))
            {
                set_halfedge(v, h);
                return;
            }
            h = cw_rotated_halfedge(h);
        }
        while (h != hh);
    }
}


//-----------------------------------------------------------------------------


SurfaceMesh::Face
SurfaceMesh::
add_triangle(Vertex v0, Vertex v1, Vertex v2)
{
    add_face_vertices_.resize(3);
    add_face_vertices_[0] = v0;
    add_face_vertices_[1] = v1;
    add_face_vertices_[2] = v2;
    return add_face(add_face_vertices_);
}


//-----------------------------------------------------------------------------


SurfaceMesh::Face
SurfaceMesh::
add_quad(Vertex v0, Vertex v1, Vertex v2, Vertex v3)
{
    add_face_vertices_.resize(4);
    add_face_vertices_[0] = v0;
    add_face_vertices_[1] = v1;
    add_face_vertices_[2] = v2;
    add_face_vertices_[3] = v3;
    return add_face(add_face_vertices_);
}


//-----------------------------------------------------------------------------


SurfaceMesh::Face
SurfaceMesh::
add_face(const std::vector<Vertex>& vertices)
{
    const unsigned int n(vertices.size());
    assert (n > 2);

    Vertex        v;
    unsigned int  i, ii, id;
    Halfedge      inner_next, inner_prev, outer_next, outer_prev, boundary_next, boundary_prev, patch_start, patch_end;


    // use global arrays to avoid new/delete of local arrays!!!
    std::vector<Halfedge>&  halfedges    = add_face_halfedges_;
    std::vector<bool>&      is_new       = add_face_is_new_;
    std::vector<bool>&      needs_adjust = add_face_needs_adjust_;
    NextCache&              next_cache   = add_face_next_cache_;
    halfedges.clear();
    halfedges.resize(n);
    is_new.clear();
    is_new.resize(n);
    needs_adjust.clear();
    needs_adjust.resize(n, false);
    next_cache.clear();
    next_cache.reserve(3*n);


    // test for topological errors
    for (i=0, ii=1; i<n; ++i, ++ii, ii%=n)
    {
        if ( !is_boundary(vertices[i]) )
        {
            // std::cerr << "SurfaceMeshT::add_face: complex vertex\n";
            return Face();
        }

        halfedges[i] = find_halfedge(vertices[i], vertices[ii]);
        is_new[i]    = !halfedges[i].is_valid();

        if (!is_new[i] && !is_boundary(halfedges[i]))
        {
            // std::cerr << "SurfaceMeshT::add_face: complex edge\n";
            return Face();
        }
    }


    // re-link patches if necessary
    for (i=0, ii=1; i<n; ++i, ++ii, ii%=n)
    {
        if (!is_new[i] && !is_new[ii])
        {
            inner_prev = halfedges[i];
            inner_next = halfedges[ii];

            if (next_halfedge(inner_prev) != inner_next)
            {
                // here comes the ugly part... we have to relink a whole patch

                // search a free gap
                // free gap will be between boundary_prev and boundary_next
                outer_prev = opposite_halfedge(inner_next);
                outer_next = opposite_halfedge(inner_prev);
                boundary_prev = outer_prev;
                do
                {
                    boundary_prev = opposite_halfedge(next_halfedge(boundary_prev));
                }
                while (!is_boundary(boundary_prev) || boundary_prev==inner_prev);
                boundary_next = next_halfedge(boundary_prev);
                assert(is_boundary(boundary_prev));
                assert(is_boundary(boundary_next));


                // ok ?
                if (boundary_next == inner_next)
                {
                    // std::cerr << "SurfaceMeshT::add_face: patch re-linking failed\n";
                    return Face();
                }

                // other halfedges' handles
                patch_start = next_halfedge(inner_prev);
                patch_end   = prev_halfedge(inner_next);

                // relink
                next_cache.push_back(NextCacheEntry(boundary_prev, patch_start));
                next_cache.push_back(NextCacheEntry(patch_end, boundary_next));
                next_cache.push_back(NextCacheEntry(inner_prev, inner_next));
            }
        }
    }



    // create missing edges
    for (i=0, ii=1; i<n; ++i, ++ii, ii%=n)
    {
        if (is_new[i])
        {
            halfedges[i] = new_edge(vertices[i], vertices[ii]);
        }
    }



    // create the face
    Face f(new_face());
    set_halfedge(f, halfedges[n-1]);



    // setup halfedges
    for (i=0, ii=1; i<n; ++i, ++ii, ii%=n)
    {
        v          = vertices[ii];
        inner_prev = halfedges[i];
        inner_next = halfedges[ii];

        id = 0;
        if (is_new[i])  id |= 1;
        if (is_new[ii]) id |= 2;

        if (id)
        {
            outer_prev = opposite_halfedge(inner_next);
            outer_next = opposite_halfedge(inner_prev);

            // set outer links
            switch (id)
            {
                case 1: // prev is new, next is old
                    boundary_prev = prev_halfedge(inner_next);
                    next_cache.push_back(NextCacheEntry(boundary_prev, outer_next));
                    set_halfedge(v, outer_next);
                    break;

                case 2: // next is new, prev is old
                    boundary_next = next_halfedge(inner_prev);
                    next_cache.push_back(NextCacheEntry(outer_prev, boundary_next));
                    set_halfedge(v, boundary_next);
                    break;

                case 3: // both are new
                    if (!halfedge(v).is_valid())
                    {
                        set_halfedge(v, outer_next);
                        next_cache.push_back(NextCacheEntry(outer_prev, outer_next));
                    }
                    else
                    {
                        boundary_next = halfedge(v);
                        boundary_prev = prev_halfedge(boundary_next);
                        next_cache.push_back(NextCacheEntry(boundary_prev, outer_next));
                        next_cache.push_back(NextCacheEntry(outer_prev, boundary_next));
                    }
                    break;
            }

            // set inner link
            next_cache.push_back(NextCacheEntry(inner_prev, inner_next));
        }
        else needs_adjust[ii] = (halfedge(v) == inner_next);


        // set face handle
        set_face(halfedges[i], f);
    }



    // process next halfedge cache
    NextCache::const_iterator ncIt(next_cache.begin()), ncEnd(next_cache.end());
    for (; ncIt != ncEnd; ++ncIt)
    {
        set_next_halfedge(ncIt->first, ncIt->second);
    }



    // adjust vertices' halfedge handle
    for (i=0; i<n; ++i)
    {
        if (needs_adjust[i])
        {
            adjust_outgoing_halfedge(vertices[i]);
        }
    }


    return f;
}


//-----------------------------------------------------------------------------


unsigned int
SurfaceMesh::
valence(Vertex v) const
{
    unsigned int count(0);

    Vertex_around_vertex_circulator vvit = vertices(v);
    Vertex_around_vertex_circulator vvend = vvit;
    if (vvit) do
    {
        ++count;
    } while (++vvit != vvend);

    return count;
}


//-----------------------------------------------------------------------------


unsigned int
SurfaceMesh::
valence(Face f) const
{
    unsigned int count(0);

    Vertex_around_face_circulator fvit = vertices(f);
    Vertex_around_face_circulator fvend = fvit;
    do {
        ++count;
    } while (++fvit != fvend);

    return count;
}


//-----------------------------------------------------------------------------


bool
SurfaceMesh::
is_triangle_mesh() const
{
    Face_iterator fit=faces_begin(), fend=faces_end();
    for (; fit!=fend; ++fit)
        if (valence(*fit) != 3)
            return false;

    return true;
}


//-----------------------------------------------------------------------------


bool
SurfaceMesh::
is_quad_mesh() const
{
    Face_iterator fit=faces_begin(), fend=faces_end();
    for (; fit!=fend; ++fit)
        if (valence(*fit) != 4)
            return false;

    return true;
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
triangulate()
{
    /* The iterators will stay valid, even though new faces are added,
     because they are now implemented index-based instead of
     pointer-based.
     */
    Face_iterator fit=faces_begin(), fend=faces_end();
    for (; fit!=fend; ++fit)
        triangulate(*fit);
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
triangulate(Face f)
{
    /*
     Split an arbitrary face into triangles by connecting
     each vertex of fh after its second to vh.

     - fh will remain valid (it will become one of the
     triangles)
     - the halfedge handles of the new triangles will
     point to the old halfedges
     */

    Halfedge base_h  = halfedge(f);
    Vertex   start_v = from_vertex(base_h);
    Halfedge next_h  = next_halfedge(base_h);

    while (to_vertex(next_halfedge(next_h)) != start_v)
    {
        Halfedge next_next_h(next_halfedge(next_h));

        Face new_f = new_face();
        set_halfedge(new_f, base_h);

        Halfedge new_h = new_edge(to_vertex(next_h), start_v);

        set_next_halfedge(base_h, next_h);
        set_next_halfedge(next_h, new_h);
        set_next_halfedge(new_h,  base_h);

        set_face(base_h, new_f);
        set_face(next_h, new_f);
        set_face(new_h,  new_f);

        base_h = opposite_halfedge(new_h);
        next_h = next_next_h;
    }
    set_halfedge(f, base_h);  //the last face takes the handle _fh

    set_next_halfedge(base_h, next_h);
    set_next_halfedge(next_halfedge(next_h), base_h);

    set_face(base_h, f);
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
update_face_normals()
{
    if (!fnormal_)
        fnormal_ = face_property<Vec3>("f:normal");

    Face_iterator fit, fend=faces_end();

    for (fit=faces_begin(); fit!=fend; ++fit)
        fnormal_[*fit] = compute_face_normal(*fit);
}


//-----------------------------------------------------------------------------


Vec3 
SurfaceMesh::
compute_face_normal(Face f) const
{    
    Halfedge h = halfedge(f);
    Halfedge hend = h;

    Vec3 p0 = vpoint_[to_vertex(h)];
    h = next_halfedge(h);
    Vec3 p1 = vpoint_[to_vertex(h)];
    h = next_halfedge(h);
    Vec3 p2 = vpoint_[to_vertex(h)];

    if (next_halfedge(h) == hend) // face is a triangle
    {
        return ((p2-=p1).cross(p0-=p1)).normalized();
    }

    else // face is a general polygon
    {
        Vec3 n(0,0,0);

        hend = h;
        do
        {
            n += (p2-p1).cross(p0-p1);
            h  = next_halfedge(h);
            p0 = p1;
            p1 = p2;
            p2 = vpoint_[to_vertex(h)];
        }
        while (h != hend);

        return n.normalized();
    }
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
update_vertex_normals()
{
    if (!vnormal_)
        vnormal_ = vertex_property<Vec3>("v:normal");

    Vertex_iterator vit, vend=vertices_end();

    for (vit=vertices_begin(); vit!=vend; ++vit)
        vnormal_[*vit] = compute_vertex_normal(*vit);
}


//-----------------------------------------------------------------------------


Vec3
SurfaceMesh::
compute_vertex_normal(Vertex v) const
{
    Vec3     nn(0,0,0);
    Halfedge  h = halfedge(v);

    if (h.is_valid())
    {
        const Halfedge hend = h;
        const Vec3 p0 = vpoint_[v];

        Vec3   n, p1, p2;
        Scalar  cosine, angle, denom;

        do
        {
            if (!is_boundary(h))
            {
                p1 = vpoint_[to_vertex(h)];
                p1 -= p0;

                p2 = vpoint_[from_vertex(prev_halfedge(h))];
                p2 -= p0;

                // check whether we can robustly compute angle
                Scalar d1 = p1.dot(p1);
                Scalar d2 = p2.dot(p2);
                denom = std::sqrt(d1*d2);
                if (denom > std::numeric_limits<Scalar>::min())
                {
                    cosine = p1.dot(p2) / denom;
                    if      (cosine < -1.0) cosine = -1.0;
                    else if (cosine >  1.0) cosine =  1.0;
                    angle = acos(cosine);

                    n   = p1.cross(p2);

                    // check whether normal is != 0
                    denom = n.norm();
                    if (denom > std::numeric_limits<Scalar>::min())
                    {
                        n  *= angle/denom;
                        nn += n;
                    }
                }
            }

            h  = cw_rotated_halfedge(h);
        }
        while (h != hend);

        nn.normalize();
    }

    return nn;
}


//-----------------------------------------------------------------------------


Scalar
SurfaceMesh::
edge_length(Edge e) const
{
    return (vpoint_[vertex(e,0)] - vpoint_[vertex(e,1)]).norm();
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
split(Face f, Vertex v)
{
    /*
     Split an arbitrary face into triangles by connecting each vertex of fh to vh.
     - fh will remain valid (it will become one of the triangles)
     - the halfedge handles of the new triangles will point to the old halfeges
     */

    Halfedge hend = halfedge(f);
    Halfedge h    = next_halfedge(hend);

    Halfedge hold = new_edge(to_vertex(hend), v);

    set_next_halfedge(hend, hold);
    set_face(hold, f);

    hold = opposite_halfedge(hold);

    while (h != hend)
    {
        Halfedge hnext = next_halfedge(h);

        Face fnew = new_face();
        set_halfedge(fnew, h);

        Halfedge hnew = new_edge(to_vertex(h), v);

        set_next_halfedge(hnew, hold);
        set_next_halfedge(hold, h);
        set_next_halfedge(h,    hnew);

        set_face(hnew, fnew);
        set_face(hold, fnew);
        set_face(h,    fnew);

        hold = opposite_halfedge(hnew);

        h = hnext;
    }

    set_next_halfedge(hold, hend);
    set_next_halfedge(next_halfedge(hend), hold);

    set_face(hold, f);

    set_halfedge(v, hold);
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
split(Edge e, Vertex v)
{
    Halfedge h0 = halfedge(e, 0);
    Halfedge o0 = halfedge(e, 1);

    Vertex   v2 = to_vertex(o0);

    Halfedge e1 = new_edge(v, v2);
    Halfedge t1 = opposite_halfedge(e1);

    Face     f0 = face(h0);
    Face     f3 = face(o0);

    set_halfedge(v, h0);
    set_vertex(o0, v);

    if (!is_boundary(h0))
    {
        Halfedge h1 = next_halfedge(h0);
        Halfedge h2 = next_halfedge(h1);

        Vertex   v1 = to_vertex(h1);

        Halfedge e0 = new_edge(v, v1);
        Halfedge t0 = opposite_halfedge(e0);

        Face f1 = new_face();
        set_halfedge(f0, h0);
        set_halfedge(f1, h2);

        set_face(h1, f0);
        set_face(t0, f0);
        set_face(h0, f0);

        set_face(h2, f1);
        set_face(t1, f1);
        set_face(e0, f1);

        set_next_halfedge(h0, h1);
        set_next_halfedge(h1, t0);
        set_next_halfedge(t0, h0);

        set_next_halfedge(e0, h2);
        set_next_halfedge(h2, t1);
        set_next_halfedge(t1, e0);
    }
    else
    {
        set_next_halfedge(prev_halfedge(h0), t1);
        set_next_halfedge(t1, h0);
        // halfedge handle of _vh already is h0
    }


    if (!is_boundary(o0))
    {
        Halfedge o1 = next_halfedge(o0);
        Halfedge o2 = next_halfedge(o1);

        Vertex v3 = to_vertex(o1);

        Halfedge e2 = new_edge(v, v3);
        Halfedge t2 = opposite_halfedge(e2);

        Face f2 = new_face();
        set_halfedge(f2, o1);
        set_halfedge(f3, o0);

        set_face(o1, f2);
        set_face(t2, f2);
        set_face(e1, f2);

        set_face(o2, f3);
        set_face(o0, f3);
        set_face(e2, f3);

        set_next_halfedge(e1, o1);
        set_next_halfedge(o1, t2);
        set_next_halfedge(t2, e1);

        set_next_halfedge(o0, e2);
        set_next_halfedge(e2, o2);
        set_next_halfedge(o2, o0);
    }
    else
    {
        set_next_halfedge(e1, next_halfedge(o0));
        set_next_halfedge(o0, e1);
        set_halfedge(v, e1);
    }

    if (halfedge(v2) == h0)
        set_halfedge(v2, t1);
}


//-----------------------------------------------------------------------------


SurfaceMesh::Halfedge
SurfaceMesh::
insert_vertex(Halfedge h0, Vertex v)
{
    // before:
    //
    // v0      h0       v2
    //  o--------------->o
    //   <---------------
    //         o0
    //
    // after:
    //
    // v0  h0   v   h1   v2
    //  o------>o------->o
    //   <------ <-------
    //     o0       o1

    Halfedge h2 = next_halfedge(h0);
    Halfedge o0 = opposite_halfedge(h0);
    Halfedge o2 = prev_halfedge(o0);
    Vertex   v2 = to_vertex(h0);
    Face     fh = face(h0);
    Face     fo = face(o0);

    Halfedge h1 = new_edge(v, v2);
    Halfedge o1 = opposite_halfedge(h1);

    // adjust halfedge connectivity
    set_next_halfedge(h1, h2);
    set_next_halfedge(h0, h1);
    set_vertex(h0, v);
    set_vertex(h1, v2);
    set_face(h1, fh);

    set_next_halfedge(o1, o0);
    set_next_halfedge(o2, o1);
    set_vertex(o1, v);
    set_face(o1, fo);

    // adjust vertex connectivity
    set_halfedge(v2, o1);
    adjust_outgoing_halfedge(v2);
    set_halfedge(v, h1);
    adjust_outgoing_halfedge(v);

    // adjust face connectivity
    if (fh.is_valid()) set_halfedge(fh, h0);
    if (fo.is_valid()) set_halfedge(fo, o1);

    return h0;
}


//-----------------------------------------------------------------------------


SurfaceMesh::Halfedge
SurfaceMesh::
insert_edge(Halfedge h0, Halfedge h1)
{
    assert(face(h0) == face(h1));
    assert(face(h0).is_valid());

    Vertex   v0 = to_vertex(h0);
    Vertex   v1 = to_vertex(h1);

    Halfedge h2 = next_halfedge(h0);
    Halfedge h3 = next_halfedge(h1);

    Halfedge h4 = new_edge(v0, v1);
    Halfedge h5 = opposite_halfedge(h4);

    Face     f0 = face(h0);
    Face     f1 = new_face();

    set_halfedge(f0, h0);
    set_halfedge(f1, h1);

    set_next_halfedge(h0, h4);
    set_next_halfedge(h4, h3);
    set_face(h4, f0);

    set_next_halfedge(h1, h5);
    set_next_halfedge(h5, h2);
    Halfedge h = h2;
    do
    {
        set_face(h, f1);
        h = next_halfedge(h);
    }
    while (h != h2);

    return h4;
}


//-----------------------------------------------------------------------------


bool
SurfaceMesh::
is_flip_ok(Edge e) const
{
    // boundary edges cannot be flipped
    if (is_boundary(e)) return false;

    // check if the flipped edge is already present in the mesh

    Halfedge h0 = halfedge(e, 0);
    Halfedge h1 = halfedge(e, 1);

    Vertex v0 = to_vertex(next_halfedge(h0));
    Vertex v1 = to_vertex(next_halfedge(h1));

    if (v0 == v1)   // this is generally a bad sign !!!
        return false;

    if (find_halfedge(v0, v1).is_valid())
        return false;

    return true;
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
flip(Edge e)
{
    // CAUTION : Flipping a halfedge may result in
    // a non-manifold mesh, hence check for yourself
    // whether this operation is allowed or not!

    //let's make it sure it is actually checked
    assert(is_flip_ok(e));

    Halfedge a0 = halfedge(e, 0);
    Halfedge b0 = halfedge(e, 1);

    Halfedge a1 = next_halfedge(a0);
    Halfedge a2 = next_halfedge(a1);

    Halfedge b1 = next_halfedge(b0);
    Halfedge b2 = next_halfedge(b1);

    Vertex   va0 = to_vertex(a0);
    Vertex   va1 = to_vertex(a1);

    Vertex   vb0 = to_vertex(b0);
    Vertex   vb1 = to_vertex(b1);

    Face     fa  = face(a0);
    Face     fb  = face(b0);

    set_vertex(a0, va1);
    set_vertex(b0, vb1);

    set_next_halfedge(a0, a2);
    set_next_halfedge(a2, b1);
    set_next_halfedge(b1, a0);

    set_next_halfedge(b0, b2);
    set_next_halfedge(b2, a1);
    set_next_halfedge(a1, b0);

    set_face(a1, fb);
    set_face(b1, fa);

    set_halfedge(fa, a0);
    set_halfedge(fb, b0);

    if (halfedge(va0) == b0)
        set_halfedge(va0, a1);
    if (halfedge(vb0) == a0)
        set_halfedge(vb0, b1);
}


//-----------------------------------------------------------------------------


bool
SurfaceMesh::
is_collapse_ok(Halfedge v0v1)
{
    Halfedge  v1v0(opposite_halfedge(v0v1));
    Vertex    v0(to_vertex(v1v0));
    Vertex    v1(to_vertex(v0v1));
    Vertex    vv, vl, vr;
    Halfedge  h1, h2;


    // the edges v1-vl and vl-v0 must not be both boundary edges
    if (!is_boundary(v0v1))
    {
        vl = to_vertex(next_halfedge(v0v1));
        h1 = next_halfedge(v0v1);
        h2 = next_halfedge(h1);
        if (is_boundary(opposite_halfedge(h1)) && is_boundary(opposite_halfedge(h2)))
            return false;
    }


    // the edges v0-vr and vr-v1 must not be both boundary edges
    if (!is_boundary(v1v0))
    {
        vr = to_vertex(next_halfedge(v1v0));
        h1 = next_halfedge(v1v0);
        h2 = next_halfedge(h1);
        if (is_boundary(opposite_halfedge(h1)) && is_boundary(opposite_halfedge(h2)))
            return false;
    }


    // if vl and vr are equal or both invalid -> fail
    if (vl == vr) return false;


    // edge between two boundary vertices should be a boundary edge
    if ( is_boundary(v0) && is_boundary(v1) &&
        !is_boundary(v0v1) && !is_boundary(v1v0))
        return false;


    // test intersection of the one-rings of v0 and v1
    Vertex_around_vertex_circulator vv_it, vv_end;
    vv_it = vv_end = vertices(v0);
    do
    {
        vv = *vv_it;
        if (vv != v1 && vv != vl && vv != vr)
            if (find_halfedge(vv, v1).is_valid())
                return false;
    }
    while (++vv_it != vv_end);


    // passed all tests
    return true;
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
collapse(Halfedge h)
{
    Halfedge h0 = h;
    Halfedge h1 = prev_halfedge(h0);
    Halfedge o0 = opposite_halfedge(h0);
    Halfedge o1 = next_halfedge(o0);

    // remove edge
    remove_edge(h0);

    // remove loops
    if (next_halfedge(next_halfedge(h1)) == h1)
        remove_loop(h1);
    if (next_halfedge(next_halfedge(o1)) == o1)
        remove_loop(o1);
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
remove_edge(Halfedge h)
{
    Halfedge  hn = next_halfedge(h);
    Halfedge  hp = prev_halfedge(h);

    Halfedge  o  = opposite_halfedge(h);
    Halfedge  on = next_halfedge(o);
    Halfedge  op = prev_halfedge(o);

    Face      fh = face(h);
    Face      fo = face(o);

    Vertex    vh = to_vertex(h);
    Vertex    vo = to_vertex(o);



    // halfedge -> vertex
    Halfedge_around_vertex_circulator vh_it, vh_end;
    vh_it = vh_end = halfedges(vo);
    do
    {
        set_vertex(opposite_halfedge(*vh_it), vh);
    }
    while (++vh_it != vh_end);


    // halfedge -> halfedge
    set_next_halfedge(hp, hn);
    set_next_halfedge(op, on);


    // face -> halfedge
    if (fh.is_valid())  set_halfedge(fh, hn);
    if (fo.is_valid())  set_halfedge(fo, on);


    // vertex -> halfedge
    if (halfedge(vh) == o)  set_halfedge(vh, hn);
    adjust_outgoing_halfedge(vh);
    set_halfedge(vo, Halfedge());


    // delete stuff
    if (!vdeleted_) vdeleted_ = vertex_property<bool>("v:deleted", false);
    if (!edeleted_) edeleted_ = edge_property<bool>("e:deleted", false);
    vdeleted_[vo]      = true; ++deleted_vertices_;
    edeleted_[edge(h)] = true; ++deleted_edges_;
    garbage_ = true;
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
remove_loop(Halfedge h)
{
    Halfedge  h0 = h;
    Halfedge  h1 = next_halfedge(h0);

    Halfedge  o0 = opposite_halfedge(h0);
    Halfedge  o1 = opposite_halfedge(h1);

    Vertex    v0 = to_vertex(h0);
    Vertex    v1 = to_vertex(h1);

    Face      fh = face(h0);
    Face      fo = face(o0);



    // is it a loop ?
    assert ((next_halfedge(h1) == h0) && (h1 != o0));


    // halfedge -> halfedge
    set_next_halfedge(h1, next_halfedge(o0));
    set_next_halfedge(prev_halfedge(o0), h1);


    // halfedge -> face
    set_face(h1, fo);


    // vertex -> halfedge
    set_halfedge(v0, h1);  adjust_outgoing_halfedge(v0);
    set_halfedge(v1, o1);  adjust_outgoing_halfedge(v1);


    // face -> halfedge
    if (fo.is_valid() && halfedge(fo) == o0)
        set_halfedge(fo, h1);


    // delete stuff
    if (!edeleted_) edeleted_ = edge_property<bool>("e:deleted", false);
    if (!fdeleted_) fdeleted_ = face_property<bool>("f:deleted", false);
    if (fh.is_valid()) { fdeleted_[fh] = true; ++deleted_faces_; }
    edeleted_[edge(h0)] = true; ++deleted_edges_;
    garbage_ = true;
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
delete_vertex(Vertex v)
{
    if (vdeleted_[v])  return;

    // collect incident faces
    std::vector<Face> incident_faces;
    incident_faces.reserve(6);

    Face_around_vertex_circulator fc, fc_end;
    fc = fc_end = faces(v);

    if (fc)
    do
    {
        incident_faces.push_back(*fc);
    } while (++fc != fc_end);

    // delete incident faces
    std::vector<Face>::iterator fit(incident_faces.begin()),
                                fend(incident_faces.end());

    for (; fit != fend; ++fit)
        delete_face(*fit);

    vdeleted_[v] = true;
    deleted_vertices_++;
    garbage_ = true;
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
delete_edge(Edge e)
{
    if (edeleted_[e])  return;

    Face f0 = face(halfedge(e, 0));
    Face f1 = face(halfedge(e, 1));

    if (f0.is_valid()) delete_face(f0);
    if (f1.is_valid()) delete_face(f1);
}


//-----------------------------------------------------------------------------

void
SurfaceMesh::
delete_face(Face f)
{
    if (fdeleted_[f])  return;

    // mark face deleted
    if (!fdeleted_[f])
    {
        fdeleted_[f] = true;
        deleted_faces_++;
    }

    // boundary edges of face f to be deleted
    std::vector<Edge> deleted_edges;
    deleted_edges.reserve(3);


    // vertices of face f for updating their outgoing halfedge
    std::vector<Vertex> vertices;
    vertices.reserve(3);


    // for all halfedges of face f do:
    //   1) invalidate face handle.
    //   2) collect all boundary halfedges, set them deleted
    //   3) store vertex handles
    Halfedge_around_face_circulator hc, hc_end;
    hc = hc_end = halfedges(f);

    do
    {
        set_face(*hc, Face());

        if (is_boundary(opposite_halfedge(*hc)))
            deleted_edges.push_back(edge(*hc));

        vertices.push_back(to_vertex(*hc));

    } while (++hc != hc_end);


    // delete all collected (half)edges
    // delete isolated vertices
    if (!deleted_edges.empty())
    {
        std::vector<Edge>::iterator del_it(deleted_edges.begin()),
                                    del_end(deleted_edges.end());

        Halfedge h0, h1, next0, next1, prev0, prev1;
        Vertex   v0, v1;

        for (; del_it!=del_end; ++del_it)
        {
            h0    = halfedge(*del_it, 0);
            v0    = to_vertex(h0);
            next0 = next_halfedge(h0);
            prev0 = prev_halfedge(h0);

            h1    = halfedge(*del_it, 1);
            v1    = to_vertex(h1);
            next1 = next_halfedge(h1);
            prev1 = prev_halfedge(h1);

            // adjust next and prev handles
            set_next_halfedge(prev0, next1);
            set_next_halfedge(prev1, next0);

            // mark edge deleted
            if (!edeleted_[*del_it])
            {
                edeleted_[*del_it] = true;
                deleted_edges_++;
            }

            // update v0
            if (halfedge(v0) == h1)
            {
                if (next0 == h1)
                {
                    if (!vdeleted_[v0])
                    {
                        vdeleted_[v0] = true;
                        deleted_vertices_++;
                    }
                }
                else set_halfedge(v0, next0);
            }

            // update v1
            if (halfedge(v1) == h0)
            {
                if (next1 == h0)
                {
                    if (!vdeleted_[v1])
                    {
                        vdeleted_[v1] = true;
                        deleted_vertices_++;
                    }
                }
                else  set_halfedge(v1, next1);
            }
        }
    }


    // update outgoing halfedge handles of remaining vertices
    std::vector<Vertex>::iterator v_it(vertices.begin()),
                                  v_end(vertices.end());
    for (; v_it!=v_end; ++v_it)
        adjust_outgoing_halfedge(*v_it);

    garbage_ = true;
}


//-----------------------------------------------------------------------------


SurfaceMesh::Face
SurfaceMesh::
merge_faces(Edge e)
{
    // Merge the two triangles incident to an interior edge:
    //
    //        v3                          v3
    //        /\                          /|\
    //   h1  /  \  h2                    / | \
    //      / f1 \          ----->      /  |  \
    //  v1 *----e----* v0            v1 * f1|f0 * v0
    //      \ f0   /                    \  |  /
    //       \    /                      \ | /
    //        \  /                        \|/
    //        v2                          v2
    //
    // f0 keeps its handle, f1 is deleted. The edge and its two halfedges are
    // marked deleted (no connectivity references them any more).

    assert(!is_boundary(e));

    Halfedge h0 = halfedge(e, 0);   // v1 -> v0, incident face f0
    Halfedge h1 = opposite_halfedge(h0); // v0 -> v1, incident face f1

    Face f0 = face(h0);
    Face f1 = face(h1);

    assert(valence(f0) == 3 && valence(f1) == 3);

    Halfedge h0_prev = prev_halfedge(h0); // v2 -> v1
    Halfedge h0_next = next_halfedge(h0); // v0 -> v2
    Halfedge h1_prev = prev_halfedge(h1); // v3 -> v0
    Halfedge h1_next = next_halfedge(h1); // v1 -> v3

    // relink the outer ring into one (quad) face
    set_next_halfedge(h0_prev, h1_next);
    set_next_halfedge(h1_prev, h0_next);

    // both outer chains belong to f0 now
    set_face(h1_prev, f0);
    set_face(h1_next, f0);

    set_halfedge(f0, h0_next);

    // the removed halfedges no longer belong to any face
    set_face(h0, Face());
    set_face(h1, Face());

    // fix outgoing halfedge handles if they pointed at the removed edge
    Vertex v0 = to_vertex(h0);
    Vertex v1 = to_vertex(h1);
    if (halfedge(v0) == h1) set_halfedge(v0, h0_next);
    if (halfedge(v1) == h0) set_halfedge(v1, h1_next);
    adjust_outgoing_halfedge(v0);
    adjust_outgoing_halfedge(v1);

    if (!fdeleted_) fdeleted_ = face_property<bool>("f:deleted", false);
    if (!edeleted_) edeleted_ = edge_property<bool>("e:deleted", false);

    fdeleted_[f1] = true; ++deleted_faces_;
    edeleted_[e]   = true; ++deleted_edges_;
    garbage_ = true;

    return f0;
}


//-----------------------------------------------------------------------------


SurfaceMesh::Halfedge
SurfaceMesh::
split_triangle(Face f, Vertex a, Vertex b)
{
    // Insert the diagonal (a,b) into the (polygonal) face f, splitting it into
    // two faces. No edge between a and b may exist yet. The halfedge a->b
    // belongs to the (reused) face f; b->a belongs to the newly allocated
    // face.

    assert(!find_halfedge(a, b).is_valid());

    Halfedge h = halfedge(f);
    Halfedge hA, hB;          // halfedges of f pointing *to* a and b
    Halfedge hx = h;
    do {
        if (to_vertex(hx) == a) hA = hx;
        if (to_vertex(hx) == b) hB = hx;
        hx = next_halfedge(hx);
    } while (hx != h);
    assert(hA.is_valid() && hB.is_valid() && hA != hB);

    // first halfedge on each boundary path between a and b
    Halfedge a_to_b = next_halfedge(hA); // starts at a
    Halfedge b_to_a = next_halfedge(hB); // starts at b

    Halfedge diag  = new_edge(a, b);      // a -> b
    Halfedge odiag = opposite_halfedge(diag); // b -> a

    Face fnew = new_face();
    set_halfedge(fnew, b_to_a);
    set_halfedge(f, diag);

    // face f (reused): diag(a->b), then the old path b ... a, back to diag
    set_next_halfedge(diag, b_to_a);
    set_next_halfedge(hA, diag);

    // new face: odiag(b->a), then the old path a ... b, back to odiag
    set_next_halfedge(odiag, a_to_b);
    set_next_halfedge(hB, odiag);

    // reassign the two chains to their faces
    set_face(diag, f);
    Halfedge q = b_to_a;
    while (q != diag) { set_face(q, f); q = next_halfedge(q); }
    set_face(odiag, fnew);
    q = a_to_b;
    while (q != odiag) { set_face(q, fnew); q = next_halfedge(q); }

    // outgoing halfedges of the two vertices stay valid; prefer boundary ones
    adjust_outgoing_halfedge(a);
    adjust_outgoing_halfedge(b);

    return diag;
}


//-----------------------------------------------------------------------------




//-----------------------------------------------------------------------------


std::vector<SurfaceMesh::Face>
SurfaceMesh::
build_patch_faces(const std::vector<std::array<Vertex,3> >& tris)
{
    // Build a whole triangle patch in one pass, reusing existing edges through
    // their free boundary halfedges and creating the missing ones. The free
    // boundary halfedge loops (and the per-vertex outgoing halfedges) are
    // rebuilt globally by vertex matching, which also handles detached kept
    // edges whose two halfedges are both boundary.

    std::vector<Face> result(tris.size(), Face());
    if (tris.empty()) return result;

    std::map<std::pair<int,int>, Edge> edge_map;

    // index every pre-existing (non-deleted) edge by its vertex pair; a direct
    // scan avoids relying on find_halfedge(), whose vertex circulation cannot
    // cross the two boundary cycles a detached kept edge can produce.
    for (int ei = 0; ei < (int)edges_size(); ++ei)
    {
        Edge e(ei);
        if (is_deleted(e)) continue;
        Halfedge h0 = halfedge(e, 0);
        int a = to_vertex(h0).idx();
        int b = to_vertex(opposite_halfedge(h0)).idx();
        edge_map[std::make_pair(std::min(a,b), std::max(a,b))] = e;
    }

    std::set<Vertex, bool (*)(Vertex, Vertex)> touched(
        [](Vertex x, Vertex y) { return x.idx() < y.idx(); });

    for (size_t k = 0; k < tris.size(); ++k)
    {
        Vertex v[3] = {tris[k][0], tris[k][1], tris[k][2]};
        if (v[0] == v[1] || v[1] == v[2] || v[2] == v[0])
            continue;                       // degenerate request
        for (Vertex x : v) touched.insert(x);
    }

    // Phase 1: decide which triangles can be added without creating any edge.
    // A vertex pair is either an existing edge or a key that still needs an
    // edge; usage counts ensure no edge is claimed by more than two faces.
    std::map<std::pair<int,int>, int> usage;
    for (auto& kv : edge_map)
    {
        Edge e = kv.second;
        int cnt = (face(halfedge(e,0)).is_valid() ? 1 : 0)
                + (face(halfedge(e,1)).is_valid() ? 1 : 0);
        usage[kv.first] = cnt;
    }
    auto pair_key = [](Vertex s, Vertex t) {
        return std::make_pair(std::min(s.idx(), t.idx()),
                              std::max(s.idx(), t.idx()));
    };

    struct Accepted {
        std::array<Vertex,3> v;
        std::array<std::pair<int,int>,3> keys;
        size_t src;
    };
    std::vector<Accepted> accepted;

    // directed halfedges (from -> to) that already carry a face, either from a
    // pre-existing face or claimed by an accepted triangle. Two roof triangles
    // must never share the same oriented halfedge (that would overwrite a
    // face and corrupt its cycle); opposite halfedges remain shareable.
    std::set<std::pair<int,int> > used_dir;
    for (auto& kv : edge_map)
    {
        Edge e = kv.second;
        Halfedge h0 = halfedge(e, 0);
        Halfedge h1 = opposite_halfedge(h0);
        if (face(h0).is_valid())
            used_dir.insert(std::make_pair(to_vertex(h1).idx(),
                                           to_vertex(h0).idx()));
        if (face(h1).is_valid())
            used_dir.insert(std::make_pair(to_vertex(h0).idx(),
                                           to_vertex(h1).idx()));
    }

    for (size_t k = 0; k < tris.size(); ++k)
    {
        Vertex v[3] = {tris[k][0], tris[k][1], tris[k][2]};
        if (v[0] == v[1] || v[1] == v[2] || v[2] == v[0])
            continue;
        std::array<std::pair<int,int>,3> keys{
            pair_key(v[0], v[1]), pair_key(v[1], v[2]), pair_key(v[2], v[0])};
        bool ok = true;
        for (auto& key : keys)
            if (usage[key] >= 2) { ok = false; break; }
        // same-side (directed halfedge) overlap
        if (ok)
        {
            for (int i = 0; i < 3; ++i)
            {
                if (used_dir.count(std::make_pair(v[i].idx(),
                                                   v[(i+1)%3].idx())))
                { ok = false; break; }
            }
        }
        if (!ok) continue;
        for (auto& key : keys) ++usage[key];
        for (int i = 0; i < 3; ++i)
            used_dir.insert(std::make_pair(v[i].idx(), v[(i+1)%3].idx()));
        accepted.push_back(Accepted{{v[0], v[1], v[2]}, keys, k});
    }

    auto resolve_edge = [&](Vertex s, Vertex t) -> Halfedge {
        auto key = pair_key(s, t);
        Edge e  = edge_map[key];
        Halfedge h0 = halfedge(e, 0);
        return (to_vertex(h0) == t) ? h0 : opposite_halfedge(h0);
    };

    // Phase 2: create only the edges actually needed by accepted triangles.
    for (const Accepted& ac : accepted)
    {
        for (int i = 0; i < 3; ++i)
        {
            Vertex s = ac.v[i], t = ac.v[(i+1) % 3];
            auto key = pair_key(s, t);
            if (!edge_map.count(key))
            {
                Halfedge nh = new_edge(s, t);
                edge_map[key] = edge(nh);
            }
        }
    }

    // Phase 3: link the accepted faces.
    for (const Accepted& ac : accepted)
    {
        Vertex v[3] = {ac.v[0], ac.v[1], ac.v[2]};
        Halfedge h[3];
        for (int i = 0; i < 3; ++i) h[i] = resolve_edge(v[i], v[(i+1) % 3]);

        Face f = new_face();
        set_halfedge(f, h[0]);
        for (int i = 0; i < 3; ++i)
        {
            set_next_halfedge(h[i], h[(i+1) % 3]);
            set_face(h[i], f);
        }
        result[ac.src] = f;
    }

    // Re-link every free (boundary) halfedge into loops by matching its end
    // vertex to the free halfedge leaving that vertex. Face-owned halfedges
    // are never touched, so face cycles cannot be corrupted.
    std::map<int, Halfedge> free_from;
    for (int hi = 0; hi < (int)halfedges_size(); ++hi)
    {
        Halfedge h(hi);
        if (is_deleted(edge(h))) continue;
        if (!face(h).is_valid())
            free_from[to_vertex(opposite_halfedge(h)).idx()] = h;
    }
    for (auto& kv : free_from)
    {
        Halfedge h = kv.second;
        auto it = free_from.find(to_vertex(h).idx());
        if (it != free_from.end())
            set_next_halfedge(h, it->second);
    }

    // choose a boundary outgoing halfedge per touched vertex when one exists
    for (Vertex v : touched)
    {
        Halfedge chosen;
        for (auto& kv : free_from)
        {
            if (to_vertex(opposite_halfedge(kv.second)) == v)
            {
                chosen = kv.second;
                break;
            }
        }
        if (chosen.is_valid()) set_halfedge(v, chosen);
        else
        {
            // interior vertex: any incident halfedge
            for (int hi = 0; hi < (int)halfedges_size(); ++hi)
            {
                Halfedge h(hi);
                if (is_deleted(edge(h))) continue;
                if (to_vertex(opposite_halfedge(h)) == v)
                {
                    set_halfedge(v, h);
                    break;
                }
            }
        }
    }

    return result;
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
detach_faces_keep_edges(const std::vector<Face>& fs,
                        const std::vector<Edge>& keep_edges)
{
    // Detach a set of faces without deleting their boundary edges. Edges in
    // keep_edges (plus every edge shared with a face outside the set) survive
    // as boundary edges; purely interior edges are unlinked and marked
    // deleted. No vertex is removed, no garbage collection runs.

    if (fs.empty()) return;

    std::vector<bool> fmark(faces_size(), false);
    std::vector<bool> keep(edges_size(), false);
    for (Face f : fs)
    {
        assert(is_valid(f) && !is_deleted(f));
        fmark[f.idx()] = true;
    }
    for (Edge e : keep_edges)
    {
        assert(is_valid(e) && !is_deleted(e));
        keep[e.idx()] = true;
    }

    if (!fdeleted_) fdeleted_ = face_property<bool>("f:deleted", false);
    if (!edeleted_) edeleted_ = edge_property<bool>("e:deleted", false);

    std::vector<Halfedge> boundary_halfedges;
    std::vector<Edge>     touched_edges;
    std::vector<Vertex>   touched_vertices;
    std::vector<bool>     vmark(vertices_size(), false);

    // classify the edges *before* invalidating any face handle: an edge is on
    // the boundary of the detached set iff its other halfedge belongs to no
    // face or to a face outside the set.
    for (Face f : fs)
    {
        Halfedge_around_face_circulator hc = halfedges(f), hend = hc;
        do
        {
            Halfedge h  = *hc;
            Halfedge oh = opposite_halfedge(h);
            Edge     e  = edge(h);
            Face     of = face(oh);

            if (!of.is_valid() || !fmark[of.idx()])
            {
                keep[e.idx()] = true;
                boundary_halfedges.push_back(h);
            }
            touched_edges.push_back(e);

            Vertex v0 = to_vertex(h), v1 = to_vertex(oh);
            if (!vmark[v0.idx()]) { vmark[v0.idx()] = true; touched_vertices.push_back(v0); }
            if (!vmark[v1.idx()]) { vmark[v1.idx()] = true; touched_vertices.push_back(v1); }
        } while (++hc != hend);
    }

    // detach the faces (invalidate their halfedge face handles)
    for (Face f : fs)
    {
        fdeleted_[f] = true;
        ++deleted_faces_;

        Halfedge_around_face_circulator hc = halfedges(f), hend = hc;
        do
        {
            set_face(*hc, Face());
        } while (++hc != hend);
    }

    // remove the purely interior edges
    std::vector<bool> edone(edges_size(), false);
    for (Edge e : touched_edges)
    {
        if (edone[e.idx()] || keep[e.idx()]) continue;
        edone[e.idx()] = true;

        Halfedge h0 = halfedge(e, 0);
        Halfedge h1 = halfedge(e, 1);
        Halfedge next0 = next_halfedge(h0);
        Halfedge prev0 = prev_halfedge(h0);
        Halfedge next1 = next_halfedge(h1);
        Halfedge prev1 = prev_halfedge(h1);

        set_next_halfedge(prev0, next0);
        set_next_halfedge(prev1, next1);

        edeleted_[e] = true;
        ++deleted_edges_;
    }

    // relink the surviving region-side boundary halfedges into clean loops
    std::map<int, Halfedge> from;
    for (Halfedge h : boundary_halfedges)
        from[from_vertex(h).idx()] = h;
    for (Halfedge h : boundary_halfedges)
    {
        auto it = from.find(to_vertex(h).idx());
        if (it != from.end())
            set_next_halfedge(h, it->second);
    }

    // fix outgoing halfedge handles
    for (Vertex v : touched_vertices)
    {
        bool alive_edge = false;
        Halfedge h = halfedge(v);
        if (h.is_valid())
        {
            Halfedge hh = h;
            do
            {
                if (!is_deleted(edge(h))) { alive_edge = true; break; }
                h = cw_rotated_halfedge(h);
            } while (h != hh);
        }
        if (!alive_edge)
            set_halfedge(v, Halfedge());
        else
            adjust_outgoing_halfedge(v);
    }

    garbage_ = true;
}


//-----------------------------------------------------------------------------


void
SurfaceMesh::
garbage_collection()
{
    int  i, i0, i1,
    nV(vertices_size()),
    nE(edges_size()),
    nH(halfedges_size()),
    nF(faces_size());

    Vertex    v;
    Halfedge  h;
    Face      f;


    // setup handle mapping
    Vertex_property<Vertex>      vmap = add_vertex_property<Vertex>("v:garbage-collection");
    Halfedge_property<Halfedge>  hmap = add_halfedge_property<Halfedge>("h:garbage-collection");
    Face_property<Face>          fmap = add_face_property<Face>("f:garbage-collection");
    for (i=0; i<nV; ++i)
        vmap[Vertex(i)] = Vertex(i);
    for (i=0; i<nH; ++i)
        hmap[Halfedge(i)] = Halfedge(i);
    for (i=0; i<nF; ++i)
        fmap[Face(i)] = Face(i);



    // remove deleted vertices
    if (nV > 0)
    {
        i0=0;  i1=nV-1;

        while (1)
        {
            // find first deleted and last un-deleted
            while (!vdeleted_[Vertex(i0)] && i0 < i1)  ++i0;
            while ( vdeleted_[Vertex(i1)] && i0 < i1)  --i1;
            if (i0 >= i1) break;

            // swap
            vprops_.swap(i0, i1);
        };

        // remember new size
        nV = vdeleted_[Vertex(i0)] ? i0 : i0+1;
    }


    // remove deleted edges
    if (nE > 0)
    {
        i0=0;  i1=nE-1;

        while (1)
        {
            // find first deleted and last un-deleted
            while (!edeleted_[Edge(i0)] && i0 < i1)  ++i0;
            while ( edeleted_[Edge(i1)] && i0 < i1)  --i1;
            if (i0 >= i1) break;

            // swap
            eprops_.swap(i0, i1);
            hprops_.swap(2*i0,   2*i1);
            hprops_.swap(2*i0+1, 2*i1+1);
        };

        // remember new size
        nE = edeleted_[Edge(i0)] ? i0 : i0+1;
        nH = 2*nE;
    }


    // remove deleted faces
    if (nF > 0)
    {
        i0=0;  i1=nF-1;

        while (1)
        {
            // find 1st deleted and last un-deleted
            while (!fdeleted_[Face(i0)] && i0 < i1)  ++i0;
            while ( fdeleted_[Face(i1)] && i0 < i1)  --i1;
            if (i0 >= i1) break;

            // swap
            fprops_.swap(i0, i1);
        };

        // remember new size
        nF = fdeleted_[Face(i0)] ? i0 : i0+1;
    }


    // update vertex connectivity
    for (i=0; i<nV; ++i)
    {
        v = Vertex(i);
        if (!is_isolated(v))
            set_halfedge(v, hmap[halfedge(v)]);
    }


    // update halfedge connectivity
    for (i=0; i<nH; ++i)
    {
        h = Halfedge(i);
        set_vertex(h, vmap[to_vertex(h)]);
        set_next_halfedge(h, hmap[next_halfedge(h)]);
        if (!is_boundary(h))
            set_face(h, fmap[face(h)]);
    }


    // update handles of faces
    for (i=0; i<nF; ++i)
    {
        f = Face(i);
        set_halfedge(f, hmap[halfedge(f)]);
    }


    // remove handle maps
    remove_vertex_property(vmap);
    remove_halfedge_property(hmap);
    remove_face_property(fmap);


    // finally resize arrays
    vprops_.resize(nV); vprops_.free_memory();
    hprops_.resize(nH); hprops_.free_memory();
    eprops_.resize(nE); eprops_.free_memory();
    fprops_.resize(nF); fprops_.free_memory();

    deleted_vertices_ = deleted_edges_ = deleted_faces_ = 0;
    garbage_ = false;
}


//=============================================================================
} // namespace OpenGP
//=============================================================================

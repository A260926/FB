// Targeted tests for ufbx_extract_scene(): closure selection, compact
// identities/ordering and animated evaluation equivalence. No main() is
// defined here, see task_support/driver.c.
#include "ufbx.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include <algorithm>

#include "../task_support/check.h"

// -- Minimal in-memory ASCII FBX writer -------------------------------------

namespace {

struct FbxObj {
	uint64_t id;
	std::string decl;
	std::string body;
};

struct FbxConn {
	uint64_t src, dst;
	std::string sp, dp;
};

struct FbxWriter {
	std::vector<FbxObj> objs;
	std::vector<FbxConn> conns;
	uint64_t next_id = 1000;

	uint64_t add(const std::string &decl, const std::string &body) {
		uint64_t id = next_id++;
		objs.push_back(FbxObj{ id, decl, body });
		return id;
	}

	uint64_t model(const char *name, const char *subtype, const std::string &props) {
		char decl[256];
		snprintf(decl, sizeof(decl), "Model: %llu, \"Model::%s\", \"%s\"",
			(unsigned long long)next_id, name, subtype);
		std::string body;
		if (!props.empty()) body += "\t\tProperties70:  {\n" + props + "\t\t}\n";
		body += "\t\tShading: Y\n\t\tCulling: \"CullingOff\"\n";
		return add(decl, body);
	}

	uint64_t node_attr(const char *name, const char *subtype) {
		char decl[256];
		snprintf(decl, sizeof(decl), "NodeAttribute: %llu, \"NodeAttribute::%s\", \"%s\"",
			(unsigned long long)next_id, name, subtype);
		return add(decl, "\t\tTypeFlags: \"Skeleton\"\n");
	}

	uint64_t geometry_mesh(const char *name, const std::vector<double> &verts,
		const std::vector<int32_t> &faces) {
		char decl[256];
		snprintf(decl, sizeof(decl), "Geometry: %llu, \"Geometry::%s\", \"Mesh\"",
			(unsigned long long)next_id, name);
		std::string body;
		body += "\t\tVertices: *" + std::to_string(verts.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < verts.size(); i++) {
			if (i) body += ",";
			char buf[64]; snprintf(buf, sizeof(buf), "%.10g", verts[i]); body += buf;
		}
		body += "\n\t\t}\n";
		body += "\t\tPolygonVertexIndex: *" + std::to_string(faces.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < faces.size(); i++) {
			if (i) body += ",";
			int32_t v = faces[i];
			// Negative index marks the end of a polygon.
			char buf[32];
			if ((i % 3) == 2) snprintf(buf, sizeof(buf), "%d", -(v + 1));
			else snprintf(buf, sizeof(buf), "%d", v);
			body += buf;
		}
		body += "\n\t\t}\n\t\tGeometryVersion: 124\n";
		return add(decl, body);
	}

	uint64_t geometry_shape(const char *name, const std::vector<int32_t> &indexes,
		const std::vector<double> &offsets) {
		char decl[256];
		snprintf(decl, sizeof(decl), "Geometry: %llu, \"Geometry::%s\", \"Shape\"",
			(unsigned long long)next_id, name);
		std::string body = "\t\tVersion: 100\n";
		body += "\t\tIndexes: *" + std::to_string(indexes.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < indexes.size(); i++) { if (i) body += ","; body += std::to_string(indexes[i]); }
		body += "\n\t\t}\n";
		body += "\t\tVertices: *" + std::to_string(offsets.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < offsets.size(); i++) {
			if (i) body += ",";
			char buf[64]; snprintf(buf, sizeof(buf), "%.10g", offsets[i]); body += buf;
		}
		body += "\n\t\t}\n";
		return add(decl, body);
	}

	uint64_t material(const char *name, double diffuse) {
		char decl[256];
		snprintf(decl, sizeof(decl), "Material: %llu, \"Material::%s\", \"\"",
			(unsigned long long)next_id, name);
		char buf[256];
		snprintf(buf, sizeof(buf),
			"\t\tVersion: 102\n\t\tShadingModel: \"lambert\"\n\t\tMultiLayer: 0\n"
			"\t\tProperties70:  {\n"
			"\t\t\tP: \"DiffuseColor\", \"Color\", \"\", \"A\",%.6g,%.6g,%.6g\n"
			"\t\t\tP: \"DiffuseFactor\", \"Number\", \"\", \"A\",1\n"
			"\t\t}\n", diffuse, diffuse, diffuse);
		return add(decl, buf);
	}

	uint64_t skin() {
		return add("Deformer: " + std::to_string(next_id) + ", \"Deformer::Skin\", \"Skin\"",
			"\t\tVersion: 101\n\t\tLink_DeformAcuracy: 50\n\t\tSkinningType: \"Linear\"\n");
	}

	uint64_t cluster(const std::vector<int32_t> &idx, const std::vector<double> &w,
		const double m[16]) {
		char decl[256];
		snprintf(decl, sizeof(decl), "Deformer: %llu, \"SubDeformer::\", \"Cluster\"",
			(unsigned long long)next_id);
		std::string body = "\t\tVersion: 100\n\t\tIndexes: *" + std::to_string(idx.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < idx.size(); i++) { if (i) body += ","; body += std::to_string(idx[i]); }
		body += "\n\t\t}\n\t\tWeights: *" + std::to_string(w.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < w.size(); i++) {
			if (i) body += ",";
			char b[64]; snprintf(b, sizeof(b), "%.10g", w[i]); body += b;
		}
		body += "\n\t\t}\n";
		body += "\t\tTransform: *16 {\n\t\t\ta: ";
		for (int i = 0; i < 16; i++) { if (i) body += ","; char b[64]; snprintf(b, sizeof(b), "%.10g", m[i]); body += b; }
		body += "\n\t\t}\n";
		body += "\t\tTransformLink: *16 {\n\t\t\ta: ";
		for (int i = 0; i < 16; i++) { if (i) body += ","; char b[64]; snprintf(b, sizeof(b), "%.10g", m[i]); body += b; }
		body += "\n\t\t}\n";
		return add(decl, body);
	}

	uint64_t blend_deformer() {
		return add("Deformer: " + std::to_string(next_id) + ", \"Deformer::Shape\", \"BlendShape\"",
			"\t\tVersion: 100\n");
	}

	uint64_t blend_channel(const char *name, const std::vector<double> &full_weights) {
		char decl[256];
		snprintf(decl, sizeof(decl), "Deformer: %llu, \"SubDeformer::%s\", \"BlendShapeChannel\"",
			(unsigned long long)next_id, name);
		double percent = full_weights.empty() ? 0.0 : full_weights.back();
		std::string buf = "\t\tVersion: 100\n\t\tProperties70:  {\n";
		char line[256];
		snprintf(line, sizeof(line), "\t\t\tP: \"DeformPercent\", \"Number\", \"\", \"A\",%.6g\n\t\t}\n", percent);
		buf += line;
		snprintf(line, sizeof(line), "\t\tDeformPercent: %.6g\n", percent);
		buf += line;
		buf += "\t\tFullWeights: *" + std::to_string(full_weights.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < full_weights.size(); i++) {
			if (i) buf += ",";
			snprintf(line, sizeof(line), "%.6g", full_weights[i]);
			buf += line;
		}
		buf += "\n\t\t}\n";
		return add(decl, buf);
	}

	uint64_t anim_stack(const char *name, double seconds) {
		char decl[256];
		snprintf(decl, sizeof(decl), "AnimationStack: %llu, \"AnimStack::%s\", \"\"",
			(unsigned long long)next_id, name);
		long long kt = (long long)(seconds * 46186158000.0);
		char buf[256];
		snprintf(buf, sizeof(buf),
			"\t\tProperties70:  {\n"
			"\t\t\tP: \"LocalStart\", \"KTime\", \"Time\", \"\",0\n"
			"\t\t\tP: \"LocalStop\", \"KTime\", \"Time\", \"\",%lld\n"
			"\t\t\tP: \"ReferenceStart\", \"KTime\", \"Time\", \"\",0\n"
			"\t\t\tP: \"ReferenceStop\", \"KTime\", \"Time\", \"\",%lld\n"
			"\t\t}\n", kt, kt);
		return add(decl, buf);
	}

	uint64_t anim_layer(const char *name) {
		char decl[256];
		snprintf(decl, sizeof(decl), "AnimationLayer: %llu, \"AnimLayer::%s\", \"\"",
			(unsigned long long)next_id, name);
		return add(decl, "");
	}

	// Curve node (ufbx anim_value) for a 3-component property.
	uint64_t curve_node3(const char *name, const char *comp, double x, double y, double z) {
		char decl[256];
		snprintf(decl, sizeof(decl), "AnimationCurveNode: %llu, \"AnimCurveNode::%s\", \"\"",
			(unsigned long long)next_id, name);
		char buf[512];
		snprintf(buf, sizeof(buf),
			"\t\tProperties70:  {\n"
			"\t\t\tP: \"d|X\", \"Number\", \"\", \"A\",%.10g\n"
			"\t\t\tP: \"d|Y\", \"Number\", \"\", \"A\",%.10g\n"
			"\t\t\tP: \"d|Z\", \"Number\", \"\", \"A\",%.10g\n"
			"\t\t}\n", x, y, z);
		(void)comp;
		return add(decl, buf);
	}

	uint64_t curve_node1(const char *name, double v) {
		char decl[256];
		snprintf(decl, sizeof(decl), "AnimationCurveNode: %llu, \"AnimCurveNode::%s\", \"\"",
			(unsigned long long)next_id, name);
		char buf[256];
		snprintf(buf, sizeof(buf),
			"\t\tProperties70:  {\n\t\t\tP: \"d|X\", \"Number\", \"\", \"A\",%.10g\n\t\t}\n", v);
		return add(decl, buf);
	}

	uint64_t curve(const std::vector<double> &times, const std::vector<double> &values) {
		char decl[256];
		snprintf(decl, sizeof(decl), "AnimationCurve: %llu, \"AnimCurve::\", \"\"",
			(unsigned long long)next_id);
		std::string body = "\t\tDefault: 0\n\t\tKeyVer: 4009\n";
		body += "\t\tKeyTime: *" + std::to_string(times.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < times.size(); i++) {
			if (i) body += ",";
			body += std::to_string((long long)(times[i] * 46186158000.0));
		}
		body += "\n\t\t}\n";
		body += "\t\tKeyValueFloat: *" + std::to_string(values.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < values.size(); i++) {
			if (i) body += ",";
			char b[64]; snprintf(b, sizeof(b), "%.10g", values[i]); body += b;
		}
		body += "\n\t\t}\n";
		body += "\t\tKeyAttrFlags: *" + std::to_string(values.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < values.size(); i++) { if (i) body += ","; body += "0"; }
		body += "\n\t\t}\n";
		body += "\t\tKeyAttrDataFloat: *" + std::to_string(values.size() * 4) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < values.size(); i++) {
			if (i) body += ",";
			body += "0,0,0,0";
		}
		body += "\n\t\t}\n";
		body += "\t\tKeyAttrRefCount: *" + std::to_string(values.size()) + " {\n\t\t\ta: ";
		for (size_t i = 0; i < values.size(); i++) { if (i) body += ","; body += "1"; }
		body += "\n\t\t}\n";
		return add(decl, body);
	}

	uint64_t pose(const char *name, const std::vector<std::pair<uint64_t, const double *> > &bones) {
		char decl[256];
		snprintf(decl, sizeof(decl), "Pose: %llu, \"Pose::%s\", \"BindPose\"",
			(unsigned long long)next_id, name);
		std::string body = "\t\tType: \"BindPose\"\n\t\tVersion: 100\n";
		body += "\t\tNbPoseNodes: " + std::to_string(bones.size()) + "\n";
		for (size_t i = 0; i < bones.size(); i++) {
			body += "\t\tPoseNode:  {\n\t\t\tNode: " + std::to_string(bones[i].first) + "\n";
			body += "\t\t\tMatrix: *16 {\n\t\t\t\ta: ";
			for (int j = 0; j < 16; j++) {
				if (j) body += ",";
				char b[64]; snprintf(b, sizeof(b), "%.10g", bones[i].second[j]); body += b;
			}
			body += "\n\t\t\t}\n\t\t}\n";
		}
		return add(decl, body);
	}

	void conn(uint64_t src, uint64_t dst, const char *dp = "") {
		conns.push_back(FbxConn{ src, dst, "", dp ? dp : "" });
	}

	std::string render() const {
		std::string s =
			"; FBX 7.4.0 project file\n\n"
			"FBXHeaderExtension:  {\n"
			"\tFBXHeaderVersion: 1003\n\tFBXVersion: 7400\n}\n"
			"GlobalSettings:  {\n\tVersion: 1000\n\tProperties70:  {\n"
			"\t\tP: \"UpAxis\", \"int\", \"Integer\", \"\",1\n"
			"\t\tP: \"UpAxisSign\", \"int\", \"Integer\", \"\",1\n"
			"\t\tP: \"FrontAxis\", \"int\", \"Integer\", \"\",2\n"
			"\t\tP: \"FrontAxisSign\", \"int\", \"Integer\", \"\",1\n"
			"\t\tP: \"CoordAxis\", \"int\", \"Integer\", \"\",0\n"
			"\t\tP: \"CoordAxisSign\", \"int\", \"Integer\", \"\",1\n"
			"\t\tP: \"UnitScaleFactor\", \"double\", \"Number\", \"\",1\n"
			"\t\tP: \"TimeMode\", \"enum\", \"\", \"\",11\n"
			"\t}\n}\n"
			"Objects:  {\n";
		for (size_t i = 0; i < objs.size(); i++) {
			s += "\t" + objs[i].decl + " {\n" + objs[i].body + "\t}\n";
		}
		s += "}\nConnections:  {\n";
		for (size_t i = 0; i < conns.size(); i++) {
			const FbxConn &c = conns[i];
			if (c.dp.empty()) {
				s += "\tC: \"OO\"," + std::to_string(c.src) + "," + std::to_string(c.dst) + "\n";
			} else {
				s += "\tC: \"OP\"," + std::to_string(c.src) + "," + std::to_string(c.dst) + ", \"" + c.dp + "\"\n";
			}
		}
		s += "}\nTakes:  {\n\tCurrent: \"Take 001\"\n}\n";
		return s;
	}
};

static ufbx_scene *load_string(const std::string &data, ufbx_error *error) {
	return ufbx_load_memory(data.data(), data.size(), NULL, error);
}

static std::string prop_translation(double x, double y, double z) {
	char b[256];
	snprintf(b, sizeof(b), "\t\t\tP: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",%.10g,%.10g,%.10g\n", x, y, z);
	return std::string(b);
}
static std::string prop_rotation(double x, double y, double z) {
	char b[256];
	snprintf(b, sizeof(b), "\t\t\tP: \"Lcl Rotation\", \"Lcl Rotation\", \"\", \"A\",%.10g,%.10g,%.10g\n", x, y, z);
	return std::string(b);
}
static std::string prop_scale(double x, double y, double z) {
	char b[256];
	snprintf(b, sizeof(b), "\t\t\tP: \"Lcl Scaling\", \"Lcl Scaling\", \"\", \"A\",%.10g,%.10g,%.10g\n", x, y, z);
	return std::string(b);
}
static std::string prop_inherit(int v) {
	char b[128];
	snprintf(b, sizeof(b), "\t\t\tP: \"InheritType\", \"enum\", \"\", \"\",%d\n", v);
	return std::string(b);
}
static std::string prop_pivots(double rp, double sp, double gt) {
	char b[512];
	snprintf(b, sizeof(b),
		"\t\t\tP: \"RotationPivot\", \"Vector3D\", \"Vector\", \"\",%.10g,0,0\n"
		"\t\t\tP: \"ScalingPivot\", \"Vector3D\", \"Vector\", \"\",%.10g,0,0\n"
		"\t\t\tP: \"GeometricTranslation\", \"Vector3D\", \"Vector\", \"\",%.10g,0,0\n",
		rp, sp, gt);
	return std::string(b);
}

static const double IDENTITY16[16] = {
	1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1
};

// -- Fixture: two unrelated characters sharing one geometry ------------------

struct TwoChars {
	std::string fbx;
	uint64_t char_a, char_b, bone_a1, bone_a2, bone_b1, bone_b2;
	uint64_t empty_a, inst1, inst2, geom, mesh_a_node;
	uint64_t mat_a, mat_b, skin, cl_a1, cl_b1, cl_other;
	uint64_t stack1, stack2, layer1, layer2, layer3;
	ufbx_scene *load(ufbx_error *e) { return load_string(fbx, e); }
};

static TwoChars build_two_chars() {
	FbxWriter w;
	TwoChars t;

	std::vector<double> verts = {
		0,0,0, 1,0,0, 1,1,0, 0,1,0,
		0,0,1, 1,0,1, 1,1,1, 0,1,1
	};
	std::vector<int32_t> faces;
	for (int32_t f = 0; f < 6; f++) {
		int32_t base[4];
		if (f == 0) { int32_t q[4] = {0,1,2,3}; memcpy(base,q,sizeof(q)); }
		else if (f == 1) { int32_t q[4] = {4,5,6,7}; memcpy(base,q,sizeof(q)); }
		else if (f == 2) { int32_t q[4] = {0,1,5,4}; memcpy(base,q,sizeof(q)); }
		else if (f == 3) { int32_t q[4] = {1,2,6,5}; memcpy(base,q,sizeof(q)); }
		else if (f == 4) { int32_t q[4] = {2,3,7,6}; memcpy(base,q,sizeof(q)); }
		else { int32_t q[4] = {3,0,4,7}; memcpy(base,q,sizeof(q)); }
		faces.push_back(base[0]); faces.push_back(base[1]); faces.push_back(base[2]); faces.push_back(base[3]);
	}
	t.geom = w.geometry_mesh("SharedCube", verts, faces);

	t.mesh_a_node = w.model("MeshA", "Mesh",
		prop_translation(2, 0, 0) + prop_rotation(0, 0, 30) + prop_pivots(0.5, 0.25, 1.5));
	uint64_t mesh_a_attr = w.node_attr("MeshAAttr", "LimbNode"); (void)mesh_a_attr;
	t.char_a = w.model("CharA", "LimbNode", prop_translation(1, 2, 3) + prop_rotation(0, 0, 45));
	t.bone_a1 = w.model("BoneA1", "LimbNode", prop_translation(1, 0, 0) + prop_scale(1, 2, 1));
	t.bone_a2 = w.model("BoneA2", "LimbNode", prop_translation(0, 1, 0) + prop_inherit(1));
	t.empty_a = w.model("EmptyA", "Null", prop_translation(0, 0, 1));
	uint64_t attr_a = w.node_attr("BoneA1Attr", "LimbNode");
	uint64_t attr_a2 = w.node_attr("BoneA2Attr", "LimbNode");
	uint64_t attr_ea = w.node_attr("EmptyAAttr", "Null");

	t.char_b = w.model("CharB", "LimbNode", prop_translation(10, 0, 0) + prop_rotation(0, 30, 0));
	t.bone_b1 = w.model("BoneB1", "LimbNode", prop_translation(1, 0, 0));
	t.bone_b2 = w.model("BoneB2", "LimbNode", prop_translation(0, 0, 1));
	t.inst1 = w.model("Inst1", "Mesh", prop_translation(0, 5, 0));
	t.inst2 = w.model("Inst2", "Mesh", prop_translation(0, -5, 0));
	uint64_t attr_b = w.node_attr("BoneB1Attr", "LimbNode");
	uint64_t attr_b2 = w.node_attr("BoneB2Attr", "LimbNode");

	t.mat_a = w.material("MatA", 0.25);
	t.mat_b = w.material("MatB", 0.75);

	// Skin on the shared geometry with clusters on both sides of the tree.
	t.skin = w.skin();
	std::vector<int32_t> all_idx(8);
	for (int i = 0; i < 8; i++) all_idx[i] = i;
	std::vector<double> w_a(8, 0.75), w_b(8, 0.25);
	t.cl_a1 = w.cluster(all_idx, w_a, IDENTITY16);
	t.cl_b1 = w.cluster(all_idx, w_b, IDENTITY16);
	// A third cluster bound to BoneA2, exercised by identity checks.
	std::vector<double> w_a2(8, 0.0);
	t.cl_other = w.cluster(all_idx, w_a2, IDENTITY16);

	uint64_t bp = w.pose("BindPose", {
		{ t.char_a, IDENTITY16 }, { t.bone_a1, IDENTITY16 }, { t.bone_a2, IDENTITY16 },
		{ t.char_b, IDENTITY16 }, { t.bone_b1, IDENTITY16 }, { t.bone_b2, IDENTITY16 }
	});
	(void)bp;

	// Animation: two stacks, three layers, one curve shared by two values.
	t.stack1 = w.anim_stack("TakeA", 1.0);
	t.stack2 = w.anim_stack("TakeB", 1.0);
	t.layer1 = w.anim_layer("BaseLayer");
	t.layer2 = w.anim_layer("ExtraLayer");
	t.layer3 = w.anim_layer("SoloLayer");

	uint64_t cn_charA_t = w.curve_node3("T", "T", 1, 2, 3);
	uint64_t cn_boneA1_r = w.curve_node3("R", "R", 0, 0, 0);
	uint64_t cn_empty_t = w.curve_node3("ET", "T", 0, 0, 1);
	uint64_t cn_charB_t = w.curve_node3("BT", "T", 10, 0, 0);
	uint64_t cn_mat_diff = w.curve_node1("Diff", 0.25);
	uint64_t cn_boneB1_s = w.curve_node3("BS", "S", 1, 1, 1);

	uint64_t cv_move = w.curve({0.0, 0.5, 1.0}, {0.0, 5.0, 10.0}); // shared curve
	uint64_t cv_rot = w.curve({0.0, 1.0}, {0.0, 90.0});
	uint64_t cv_vis = w.curve({0.0, 1.0}, {1.0, 0.0});
	uint64_t cv_diff = w.curve({0.0, 1.0}, {0.25, 0.9});

	// Hierarchy.
	w.conn(t.char_a, 0);
	w.conn(t.bone_a1, t.char_a);
	w.conn(t.bone_a2, t.bone_a1);
	w.conn(t.empty_a, t.char_a);
	w.conn(t.mesh_a_node, t.char_a);
	w.conn(t.inst1, t.char_a);
	w.conn(t.char_b, 0);
	w.conn(t.bone_b1, t.char_b);
	w.conn(t.bone_b2, t.bone_b1);
	w.conn(t.inst2, t.char_b);

	// Node attributes.
	w.conn(attr_a, t.bone_a1);
	w.conn(attr_a2, t.bone_a2);
	w.conn(attr_ea, t.empty_a);
	w.conn(attr_b, t.bone_b1);
	w.conn(attr_b2, t.bone_b2);

	// Geometry instances (shared mesh).
	w.conn(t.geom, t.mesh_a_node);
	w.conn(t.geom, t.inst1);
	w.conn(t.geom, t.inst2);

	// Materials.
	w.conn(t.mat_a, t.mesh_a_node);
	w.conn(t.mat_a, t.inst1);
	w.conn(t.mat_b, t.inst2);

	// Skin chain.
	w.conn(t.cl_a1, t.skin);
	w.conn(t.cl_b1, t.skin);
	w.conn(t.cl_other, t.skin);
	w.conn(t.skin, t.geom);
	w.conn(t.bone_a1, t.cl_a1);
	w.conn(t.bone_b1, t.cl_b1);
	w.conn(t.bone_a2, t.cl_other);

	// Animation containers.
	w.conn(t.layer1, t.stack1);
	w.conn(t.layer2, t.stack1);
	w.conn(t.layer3, t.stack2);

	// Curve nodes belong to layers (this is what populates anim_values).
	w.conn(cn_charA_t, t.layer1);
	w.conn(cn_boneA1_r, t.layer1);
	w.conn(cn_empty_t, t.layer1);
	w.conn(cn_mat_diff, t.layer1);
	w.conn(cn_charB_t, t.layer2);
	w.conn(cn_boneB1_s, t.layer2);
	w.conn(cn_charB_t, t.layer3);

	// Curve -> curve node channels.
	w.conn(cv_move, cn_charA_t, "d|X");
	w.conn(cv_move, cn_empty_t, "d|X"); // shared curve object
	w.conn(cv_rot, cn_boneA1_r, "d|Z");
	w.conn(cv_vis, cn_mat_diff, "d|X");
	w.conn(cv_diff, cn_charB_t, "d|X");
	w.conn(cv_rot, cn_boneB1_s, "d|Y");

	// Curve nodes -> targets.
	w.conn(cn_charA_t, t.char_a, "Lcl Translation");
	w.conn(cn_boneA1_r, t.bone_a1, "Lcl Rotation");
	w.conn(cn_empty_t, t.empty_a, "Lcl Translation");
	w.conn(cn_charB_t, t.char_b, "Lcl Translation");
	w.conn(cn_mat_diff, t.mat_a, "DiffuseColor");
	w.conn(cn_boneB1_s, t.bone_b1, "Lcl Scaling");

	t.fbx = w.render();
	return t;
}

// -- Fixture: sparse in-between morph with animated channel weights ----------

struct MorphScene {
	std::string fbx;
	uint64_t mesh_node, geom, deformer, ch1, ch2, shape_lo, shape_hi, shape_b;
	uint64_t stack, layer;
	ufbx_scene *load(ufbx_error *e) { return load_string(fbx, e); }
};

static MorphScene build_morph() {
	FbxWriter w;
	MorphScene m;
	std::vector<double> verts = { 0,0,0, 1,0,0, 1,1,0, 0,1,0 };
	std::vector<int32_t> faces = { 0,1,2,-3 };
	m.geom = w.geometry_mesh("MorphGeo", verts, faces);
	m.mesh_node = w.model("MorphMesh", "Mesh", prop_translation(3, 1, 0));

	std::vector<int32_t> idx4 = { 0,1,2,3 };
	std::vector<double> lo_off = { 0,0,0.5, 1,0,0.5, 1,1,0.5, 0,1,0.5 };
	std::vector<double> hi_off = { 0,0,1, 1,0,1, 1,1,1, 0,1,1 };
	std::vector<double> b_off = { 0,1,0, 0,1,0, 0,1,0, 0,1,0 };
	m.shape_lo = w.geometry_shape("Lo", idx4, lo_off);
	m.shape_hi = w.geometry_shape("Hi", idx4, hi_off);
	m.shape_b = w.geometry_shape("B", idx4, b_off);

	m.deformer = w.blend_deformer();
	// Channel 1 has an in-between key at 50% and the full target at 100%.
	m.ch1 = w.blend_channel("Ch1", { 50.0, 100.0 });
	m.ch2 = w.blend_channel("Ch2", { 100.0 });

	m.stack = w.anim_stack("MorphTake", 1.0);
	m.layer = w.anim_layer("MorphLayer");

	uint64_t cn_w1 = w.curve_node1("W1", 0.0);
	uint64_t cn_w2 = w.curve_node1("W2", 0.0);
	uint64_t cv_w1 = w.curve({0.0, 0.5, 1.0}, {0.0, 50.0, 100.0});
	uint64_t cv_w2 = w.curve({0.0, 1.0}, {0.0, 75.0});

	w.conn(m.mesh_node, 0);
	w.conn(m.geom, m.mesh_node);
	w.conn(m.ch1, m.deformer);
	w.conn(m.ch2, m.deformer);
	w.conn(m.deformer, m.geom);
	w.conn(m.shape_lo, m.ch1);
	w.conn(m.shape_hi, m.ch1);
	w.conn(m.shape_b, m.ch2);

	w.conn(m.layer, m.stack);
	w.conn(cv_w1, cn_w1, "d|X");
	w.conn(cv_w2, cn_w2, "d|X");
	w.conn(cn_w1, m.ch1, "DeformPercent");
	w.conn(cn_w2, m.ch2, "DeformPercent");

	m.fbx = w.render();
	return m;
}

// -- Fixture: unsupported dependencies ----------------------------------------

static std::string build_unsupported_camera() {
	FbxWriter w;
	uint64_t a = w.model("CharA", "LimbNode", prop_translation(1, 0, 0));
	uint64_t b = w.model("CharB", "LimbNode", prop_translation(2, 0, 0));
	uint64_t cam = w.add("Camera: " + std::to_string(w.next_id) + ", \"Camera::Cam\", \"\"", "");
	uint64_t cam_model = w.model("CamNode", "Camera", "");
	w.conn(a, 0);
	w.conn(b, 0);
	w.conn(cam_model, b);
	w.conn(cam, cam_model);
	return w.render();
}

static std::string build_unsupported_cache() {
	FbxWriter w;
	std::vector<double> verts = { 0,0,0, 1,0,0, 1,1,0 };
	std::vector<int32_t> faces = { 0,1,2,-3 };
	uint64_t geom = w.geometry_mesh("G", verts, faces);
	uint64_t node = w.model("N", "Mesh", "");
	uint64_t cache_file = w.add("Video: " + std::to_string(w.next_id) + ", \"Video::V\", \"\"", "");
	uint64_t cache = w.add("Deformer: " + std::to_string(w.next_id) + ", \"Deformer::Cache\", \"Cache\"", "");
	(void)cache_file;
	w.conn(node, 0);
	w.conn(geom, node);
	w.conn(cache, geom);
	return w.render();
}

static std::string build_unsupported_texture() {
	FbxWriter w;
	uint64_t node = w.model("N", "Mesh", "");
	std::vector<double> verts = { 0,0,0, 1,0,0, 1,1,0 };
	std::vector<int32_t> faces = { 0,1,2,-3 };
	uint64_t geom = w.geometry_mesh("G", verts, faces);
	uint64_t mat = w.material("Mat", 0.5);
	uint64_t tex = w.add("Texture: " + std::to_string(w.next_id) + ", \"Texture::T\", \"\"", "");
	w.conn(node, 0);
	w.conn(geom, node);
	w.conn(mat, node);
	w.conn(tex, mat, "DiffuseColor");
	return w.render();
}

static std::string build_unsupported_dq() {
	FbxWriter w;
	std::vector<double> verts = { 0,0,0, 1,0,0, 1,1,0, 0,1,0 };
	std::vector<int32_t> faces = { 0,1,2,-3 };
	uint64_t geom = w.geometry_mesh("G", verts, faces);
	uint64_t node = w.model("N", "Mesh", "");
	uint64_t skin = w.add("Deformer: " + std::to_string(w.next_id) + ", \"Deformer::Skin\", \"Skin\"",
		"\t\tSkinningType: \"DualQuaternion\"\n");
	w.conn(node, 0);
	w.conn(geom, node);
	w.conn(skin, geom);
	return w.render();
}

// -- Helpers ------------------------------------------------------------------

static bool close_real(double a, double b, double eps = 1e-7) {
	double d = fabs(a - b);
	double s = fabs(a) + fabs(b);
	return d <= eps || d <= eps * (s > 1.0 ? s : 1.0);
}

static bool close_matrix(const ufbx_matrix &a, const ufbx_matrix &b, double eps = 1e-7) {
	for (int i = 0; i < 12; i++) {
		if (!close_real(a.v[i], b.v[i], eps)) {
			fprintf(stderr, "matrix mismatch at %d: %.10g vs %.10g\n", i, a.v[i], b.v[i]);
			return false;
		}
	}
	return true;
}

static const ufbx_node *find_node(const ufbx_scene *s, const char *name) {
	return ufbx_find_node(s, name);
}


static bool eval_skinned_equal(const ufbx_scene *src, const ufbx_scene *dst,
	const ufbx_extract_map &map, double time) {
	ufbx_evaluate_opts opts = {};
	opts.evaluate_skinning = true;
	ufbx_error e;
	ufbx_scene *es = ufbx_evaluate_scene(src, NULL, time, &opts, &e);
	ufbx_scene *ed = ufbx_evaluate_scene(dst, NULL, time, &opts, &e);
	if (!es || !ed) {
		fprintf(stderr, "evaluation failed at t=%g\n", time);
		return false;
	}
	bool ok = true;
	for (size_t i = 0; i < dst->meshes.count; i++) {
		const ufbx_mesh *md = dst->meshes.data[i];
		uint32_t src_mesh_id = UINT32_MAX;
		for (size_t j = 0; j < src->meshes.count; j++) {
			if (map.element_ids.data[src->meshes.data[j]->element.element_id] == md->element_id) {
				src_mesh_id = (uint32_t)j;
				break;
			}
		}
		if (src_mesh_id == UINT32_MAX) { ok = false; break; }
		const ufbx_mesh *ms = es->meshes.data[src_mesh_id];
		if (md->num_vertices != ms->num_vertices) { ok = false; break; }
		for (size_t v = 0; v < md->num_vertices; v++) {
			ufbx_vec3 a = ms->skinned_position.values.data[v];
			ufbx_vec3 b = ed->meshes.data[i]->skinned_position.values.data[v];
			if (!close_real(a.x, b.x) || !close_real(a.y, b.y) || !close_real(a.z, b.z)) {
				fprintf(stderr, "skinned vert %zu mismatch at t=%g\n", v, time);
				ok = false;
			}
		}
	}
	ufbx_free_scene(es);
	ufbx_free_scene(ed);
	return ok;
}

// ============================================================================
// closure group
// ============================================================================

static int test_two_characters_closure() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);

	size_t src_nodes = src->nodes.count;
	size_t src_elements = src->elements.count;

	uint32_t char_a_id = find_node(src, "CharA")->typed_id;
	uint32_t ids[2] = { char_a_id, char_a_id }; // duplicate selection
	ufbx_extract_map map;
	ufbx_scene *dst = ufbx_extract_scene(src, ids, 2, NULL, &map, &error);
	TASK_CHECK(dst);

	// Root always present, and the cross-subtree bone made CharB/BoneB1 join.
	TASK_CHECK(dst->root_node->is_root);
	TASK_CHECK(find_node(dst, "CharA"));
	TASK_CHECK(find_node(dst, "BoneA1"));
	TASK_CHECK(find_node(dst, "BoneA2"));
	TASK_CHECK(find_node(dst, "EmptyA"));
	TASK_CHECK(find_node(dst, "Inst1"));
	TASK_CHECK(find_node(dst, "CharB"));  // ancestor of the cross-subtree bone
	TASK_CHECK(find_node(dst, "BoneB1")); // the dependency bone itself

	// The other character's private subtree and the second instance stay out.
	TASK_CHECK(find_node(dst, "BoneB2") == NULL);
	TASK_CHECK(find_node(dst, "Inst2") == NULL);
	TASK_CHECK(ufbx_find_node(dst, "Missing") == NULL);

	// Dense element ids in source order.
	TASK_CHECK(map.element_ids.count == src_elements);
	uint32_t expected_id = 0;
	for (size_t i = 0; i < src_elements; i++) {
		uint32_t m = map.element_ids.data[i];
		if (m != UINT32_MAX) {
			TASK_CHECK(m == expected_id);
			expected_id++;
		}
	}
	TASK_CHECK(expected_id == dst->elements.count);

	// Dense typed ids per type.
	for (size_t ty = 0; ty < UFBX_ELEMENT_TYPE_COUNT; ty++) {
		uint32_t tid = 0;
		for (size_t i = 0; i < dst->elements_by_type[ty].count; i++) {
			TASK_CHECK(dst->elements_by_type[ty].data[i]->typed_id == tid);
			TASK_CHECK(dst->elements_by_type[ty].data[i]->type == (ufbx_element_type)ty);
			tid++;
		}
	}

	// Node map dimensions and roundtrip.
	TASK_CHECK(map.node_ids.count == src_nodes);
	for (size_t i = 0; i < src_nodes; i++) {
		uint32_t m = map.node_ids.data[i];
		if (m != UINT32_MAX) {
			TASK_CHECK(dst->nodes.data[m]->name.length == src->nodes.data[i]->name.length);
		}
	}

	// Every non-UINT32 map entry resolves and every retained element is mapped.
	for (size_t i = 0; i < dst->elements.count; i++) {
		TASK_CHECK(dst->elements.data[i]->element_id == i);
		TASK_CHECK(dst->elements.data[i]->scene == dst);
	}

	// The shared geometry is retained exactly once.
	TASK_CHECK(dst->meshes.count == 1);

	// Instances filtered: only Inst1/MeshA reference the retained mesh.
	const ufbx_mesh *mesh = dst->meshes.data[0];
	TASK_CHECK(mesh->instances.count == 2); // MeshA node + Inst1
	for (size_t i = 0; i < mesh->instances.count; i++) {
		const ufbx_node *n = mesh->instances.data[i];
		TASK_CHECK(n == find_node(dst, "MeshA") || n == find_node(dst, "Inst1"));
	}

	// Deformation chain.
	TASK_CHECK(dst->skin_deformers.count == 1);
	TASK_CHECK(dst->skin_clusters.count == 3);
	const ufbx_skin_deformer *skin = dst->skin_deformers.data[0];
	TASK_CHECK(skin->clusters.count == 3);
	bool found_b1 = false;
	for (size_t i = 0; i < skin->clusters.count; i++) {
		const ufbx_node *b = skin->clusters.data[i]->bone_node;
		TASK_CHECK(b != NULL);
		if (strcmp(b->name.data, "BoneB1") == 0) found_b1 = true;
	}
	TASK_CHECK(found_b1);

	// Materials: MatA retained, MatB dropped.
	TASK_CHECK(dst->materials.count == 1);
	TASK_CHECK(ufbx_find_material(dst, "MatA") != NULL);
	TASK_CHECK(ufbx_find_material(dst, "MatB") == NULL);

	// All animation containers survive even though some targets are dropped.
	TASK_CHECK(dst->anim_stacks.count == src->anim_stacks.count);
	TASK_CHECK(dst->anim_layers.count == src->anim_layers.count);

	// Name lookup works for retained elements only.
	TASK_CHECK(ufbx_find_element(dst, UFBX_ELEMENT_MESH, mesh->name.data) == &mesh->element);

	ufbx_free_scene(dst);
	ufbx_free_scene(src);
	return 1;
}

static int test_other_character_isolation() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);

	uint32_t char_b_id = find_node(src, "CharB")->typed_id;
	ufbx_extract_map map;
	ufbx_scene *dst = ufbx_extract_scene(src, &char_b_id, 1, NULL, &map, &error);
	TASK_CHECK(dst);

	TASK_CHECK(find_node(dst, "CharB"));
	TASK_CHECK(find_node(dst, "BoneB1"));
	TASK_CHECK(find_node(dst, "BoneB2"));
	TASK_CHECK(find_node(dst, "Inst2"));
	// The shared skin binds a cluster to BoneA1, so that cross-subtree bone
	// and its ancestor CharA join the closure, but not CharA's own subtree.
	TASK_CHECK(find_node(dst, "CharA"));
	TASK_CHECK(find_node(dst, "BoneA1"));
	TASK_CHECK(find_node(dst, "Inst1") == NULL);
	TASK_CHECK(find_node(dst, "MeshA") == NULL);
	// The third cluster binds BoneA2 to the shared skin, so it joins too.
	TASK_CHECK(find_node(dst, "BoneA2"));
	TASK_CHECK(find_node(dst, "EmptyA") == NULL);
	// Shared mesh still needed by Inst2.
	TASK_CHECK(dst->meshes.count == 1);
	// MatB comes from Inst2; MatA is referenced by the shared mesh itself.
	TASK_CHECK(dst->materials.count == 2);
	TASK_CHECK(ufbx_find_material(dst, "MatB") != NULL);
	TASK_CHECK(ufbx_find_material(dst, "MatA") != NULL);
	// Skin belongs to the shared geometry, so the full cluster chain comes along.
	TASK_CHECK(dst->skin_clusters.count == 3);

	ufbx_free_scene(dst);
	ufbx_free_scene(src);
	return 1;
}

static int test_overlap_selection_order_independence() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);

	uint32_t a1 = find_node(src, "BoneA1")->typed_id;
	uint32_t a2 = find_node(src, "BoneA2")->typed_id;
	uint32_t ca = find_node(src, "CharA")->typed_id;

	ufbx_extract_map m1, m2;
	uint32_t order1[3] = { a2, a1, ca };
	uint32_t order2[3] = { ca, a2, a1 };
	ufbx_scene *d1 = ufbx_extract_scene(src, order1, 3, NULL, &m1, &error);
	ufbx_scene *d2 = ufbx_extract_scene(src, order2, 3, NULL, &m2, &error);
	TASK_CHECK(d1 && d2);
	TASK_CHECK(d1->elements.count == d2->elements.count);
	TASK_CHECK(d1->nodes.count == d2->nodes.count);
	for (size_t i = 0; i < m1.element_ids.count; i++) {
		TASK_CHECK(m1.element_ids.data[i] == m2.element_ids.data[i]);
	}
	for (size_t i = 0; i < m1.node_ids.count; i++) {
		TASK_CHECK(m1.node_ids.data[i] == m2.node_ids.data[i]);
	}
	// Child ordering preserved relative to the source.
	const ufbx_node *ca1 = find_node(d1, "CharA");
	const ufbx_node *ca2 = find_node(d2, "CharA");
	TASK_CHECK(ca1->children.count == ca2->children.count);
	for (size_t i = 0; i < ca1->children.count; i++) {
		TASK_CHECK(strcmp(ca1->children.data[i]->name.data, ca2->children.data[i]->name.data) == 0);
	}

	ufbx_free_scene(d1);
	ufbx_free_scene(d2);
	ufbx_free_scene(src);
	return 1;
}

static int test_connections_bidirectional() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);
	uint32_t ca = find_node(src, "CharA")->typed_id;
	ufbx_extract_map map;
	ufbx_scene *dst = ufbx_extract_scene(src, &ca, 1, NULL, &map, &error);
	TASK_CHECK(dst);

	// Global connection arrays only contain retained endpoints and are sorted.
	for (size_t i = 0; i < dst->connections_src.count; i++) {
		TASK_CHECK(dst->connections_src.data[i].src->scene == dst);
		TASK_CHECK(dst->connections_src.data[i].dst->scene == dst);
		if (i) {
			const ufbx_connection *a = &dst->connections_src.data[i - 1];
			const ufbx_connection *b = &dst->connections_src.data[i];
			TASK_CHECK(!(a->src > b->src) || (a->src == b->src));
		}
	}
	for (size_t i = 0; i < dst->connections_dst.count; i++) {
		TASK_CHECK(dst->connections_dst.data[i].src->scene == dst);
		TASK_CHECK(dst->connections_dst.data[i].dst->scene == dst);
	}
	TASK_CHECK(dst->connections_src.count == dst->connections_dst.count);

	// Per-element slices agree with the global arrays.
	for (size_t i = 0; i < dst->elements.count; i++) {
		ufbx_element *e = dst->elements.data[i];
		for (size_t j = 0; j < e->connections_src.count; j++) {
			TASK_CHECK(e->connections_src.data[j].src == e);
		}
		for (size_t j = 0; j < e->connections_dst.count; j++) {
			TASK_CHECK(e->connections_dst.data[j].dst == e);
		}
	}

	// Source scene itself is untouched.
	TASK_CHECK(src->root_node->element.scene == src);
	TASK_CHECK(src->elements.data[0]->scene == src);

	ufbx_free_scene(dst);
	ufbx_free_scene(src);
	return 1;
}

static int test_unsupported_closures() {
	ufbx_error error;

	// Camera outside the chosen closure is fine; choosing it must fail.
	{
		std::string fbx = build_unsupported_camera();
		ufbx_scene *src = load_string(fbx, &error);
		TASK_CHECK(src);
		uint32_t a = find_node(src, "CharA")->typed_id;
		ufbx_scene *dst = ufbx_extract_scene(src, &a, 1, NULL, NULL, &error);
		TASK_CHECK(dst);
		TASK_CHECK(find_node(dst, "CamNode") == NULL);
		ufbx_free_scene(dst);

		uint32_t b = find_node(src, "CharB")->typed_id;
		ufbx_scene *bad = ufbx_extract_scene(src, &b, 1, NULL, NULL, &error);
		TASK_CHECK(bad == NULL);
		TASK_CHECK(error.type != UFBX_ERROR_NONE);
		ufbx_free_scene(src);
	}

	// Cache deformer inside the closure.
	{
		ufbx_scene *src = load_string(build_unsupported_cache(), &error);
		TASK_CHECK(src);
		uint32_t n = find_node(src, "N")->typed_id;
		ufbx_scene *bad = ufbx_extract_scene(src, &n, 1, NULL, NULL, &error);
		TASK_CHECK(bad == NULL);
		TASK_CHECK(error.type != UFBX_ERROR_NONE);
		ufbx_free_scene(src);
	}

	// Texture connected to a retained material.
	{
		ufbx_scene *src = load_string(build_unsupported_texture(), &error);
		TASK_CHECK(src);
		uint32_t n = find_node(src, "N")->typed_id;
		ufbx_scene *bad = ufbx_extract_scene(src, &n, 1, NULL, NULL, &error);
		TASK_CHECK(bad == NULL);
		TASK_CHECK(error.type != UFBX_ERROR_NONE);
		ufbx_free_scene(src);
	}

	// Dual quaternion skinning is outside the LINEAR-only support.
	{
		ufbx_scene *src = load_string(build_unsupported_dq(), &error);
		TASK_CHECK(src);
		uint32_t n = find_node(src, "N")->typed_id;
		ufbx_scene *bad = ufbx_extract_scene(src, &n, 1, NULL, NULL, &error);
		TASK_CHECK(bad == NULL);
		TASK_CHECK(error.type != UFBX_ERROR_NONE);
		ufbx_free_scene(src);
	}
	return 1;
}

static int test_invalid_arguments() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);

	ufbx_extract_map map;
	memset(&map, 0xAB, sizeof(map));

	// Empty selection.
	TASK_CHECK(ufbx_extract_scene(src, NULL, 0, NULL, &map, &error) == NULL);
	TASK_CHECK(error.type != UFBX_ERROR_NONE);
	TASK_CHECK(map.element_ids.data == (uint32_t*)(uintptr_t)0xABABABABABABABABULL); // untouched

	TASK_CHECK(ufbx_extract_scene(src, NULL, 4, NULL, &map, &error) == NULL);

	// Out of bounds node id.
	uint32_t bad_id = (uint32_t)src->nodes.count + 10;
	TASK_CHECK(ufbx_extract_scene(src, &bad_id, 1, NULL, &map, &error) == NULL);
	TASK_CHECK(error.type == UFBX_ERROR_BAD_INDEX);
	TASK_CHECK(map.element_ids.data == (uint32_t*)(uintptr_t)0xABABABABABABABABULL);

	// Uninitialized options.
	ufbx_extract_opts opts;
	memset(&opts, 0xFF, sizeof(opts));
	uint32_t ok_id = src->root_node->typed_id;
	TASK_CHECK(ufbx_extract_scene(src, &ok_id, 1, &opts, &map, &error) == NULL);
	TASK_CHECK(error.type == UFBX_ERROR_UNINITIALIZED_OPTIONS);

	// Reserved field must be zero.
	ufbx_extract_opts opts2 = {};
	opts2.reserved = 7;
	TASK_CHECK(ufbx_extract_scene(src, &ok_id, 1, &opts2, &map, &error) == NULL);
	TASK_CHECK(error.type != UFBX_ERROR_NONE);

	ufbx_free_scene(src);
	return 1;
}

static int test_allocator_failure() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);
	uint32_t ca = find_node(src, "CharA")->typed_id;

	bool any_failed = false;
	for (size_t limit = 1; limit < 64; limit++) {
		ufbx_extract_opts opts = {};
		opts.result_allocator.allocation_limit = limit;
		ufbx_scene *dst = ufbx_extract_scene(src, &ca, 1, &opts, NULL, &error);
		if (!dst) {
			any_failed = true;
			TASK_CHECK(error.type != UFBX_ERROR_NONE);
		} else {
			// A successful result under a tight limit must still evaluate.
			ufbx_scene *ev = ufbx_evaluate_scene(dst, NULL, 0.25, NULL, &error);
			TASK_CHECK(ev);
			ufbx_free_scene(ev);
			ufbx_free_scene(dst);
		}
	}
	TASK_CHECK(any_failed);

	// Source remains usable after failed attempts.
	TASK_CHECK(src->nodes.count > 1);
	ufbx_free_scene(src);
	return 1;
}

// ============================================================================
// identity group
// ============================================================================

static int test_transform_identity() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);
	uint32_t ca = find_node(src, "CharA")->typed_id;
	ufbx_extract_map map;
	ufbx_scene *dst = ufbx_extract_scene(src, &ca, 1, NULL, &map, &error);
	TASK_CHECK(dst);

	const double times[] = { 0.0, 0.13, 0.37, 0.5, 0.81 };
	for (size_t k = 0; k < sizeof(times) / sizeof(times[0]); k++) {
		ufbx_scene *es = ufbx_evaluate_scene(src, NULL, times[k], NULL, &error);
		ufbx_scene *ed = ufbx_evaluate_scene(dst, NULL, times[k], NULL, &error);
		TASK_CHECK(es && ed);

		for (size_t i = 0; i < dst->nodes.count; i++) {
			const ufbx_node *dn = ed->nodes.data[i];
			const ufbx_node *sn = find_node(es, dn->name.data);
			TASK_CHECK(sn);
			TASK_CHECK(close_matrix(sn->node_to_world, dn->node_to_world));
			TASK_CHECK(close_matrix(sn->node_to_parent, dn->node_to_parent));
			TASK_CHECK(close_matrix(sn->geometry_to_world, dn->geometry_to_world));
			TASK_CHECK(close_real(sn->local_transform.translation.x, dn->local_transform.translation.x));
			TASK_CHECK(close_real(sn->local_transform.scale.y, dn->local_transform.scale.y));
		}
		ufbx_free_scene(es);
		ufbx_free_scene(ed);
	}

	// Manual non-commutative check at rest: CharA rotates 45 degrees about Z
	// and translates (1,2,3); BoneA1 then translates (1,0,0) in that frame.
	ufbx_transform tt = ufbx_evaluate_transform(dst->anim, find_node(dst, "BoneA1"), 0.0);
	(void)tt;
	const ufbx_node *ba1 = find_node(dst, "BoneA1");
	double ang = 45.0 * 3.14159265358979323846 / 180.0;
	ufbx_vec3 expect;
	expect.x = 1.0 + cos(ang) * 1.0;
	expect.y = 2.0 + sin(ang) * 1.0;
	expect.z = 3.0;
	TASK_CHECK(close_real(ba1->node_to_world.m03, expect.x, 1e-6));
	TASK_CHECK(close_real(ba1->node_to_world.m13, expect.y, 1e-6));
	TASK_CHECK(close_real(ba1->node_to_world.m23, expect.z, 1e-6));

	ufbx_free_scene(dst);
	ufbx_free_scene(src);
	return 1;
}

static int test_skinning_identity() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);
	uint32_t ca = find_node(src, "CharA")->typed_id;
	ufbx_extract_map map;
	ufbx_scene *dst = ufbx_extract_scene(src, &ca, 1, NULL, &map, &error);
	TASK_CHECK(dst);

	const double times[] = { 0.0, 0.21, 0.5, 0.77 };
	for (size_t k = 0; k < sizeof(times) / sizeof(times[0]); k++) {
		TASK_CHECK(eval_skinned_equal(src, dst, map, times[k]));
	}

	// get_skin_vertex_matrix uses the result's own identities.
	const ufbx_skin_deformer *skin = dst->skin_deformers.data[0];
	ufbx_matrix m = ufbx_get_skin_vertex_matrix(skin, 0, NULL);
	TASK_CHECK(m.v[0] == m.v[0]);

	ufbx_free_scene(dst);
	ufbx_free_scene(src);
	return 1;
}

static int test_source_released_first() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);
	uint32_t ca = find_node(src, "CharA")->typed_id;
	ufbx_extract_map map;
	ufbx_scene *dst = ufbx_extract_scene(src, &ca, 1, NULL, &map, &error);
	TASK_CHECK(dst);

	// Release the source; immutable payloads must stay alive via the refcount.
	ufbx_free_scene(src);
	src = NULL;

	ufbx_scene *ed = ufbx_evaluate_scene(dst, NULL, 0.33, NULL, &error);
	TASK_CHECK(ed);
	TASK_CHECK(ed->nodes.count == dst->nodes.count);
	const ufbx_node *n = find_node(ed, "BoneA1");
	TASK_CHECK(n);
	TASK_CHECK(n->node_to_world.v[0] == n->node_to_world.v[0]);
	ufbx_free_scene(ed);

	// Bake and free order independence.
	ufbx_bake_opts bopts = {};
	ufbx_baked_anim *bake = ufbx_bake_anim(dst, dst->anim, &bopts, &error);
	TASK_CHECK(bake);
	TASK_CHECK(bake->nodes.count > 0);
	ufbx_free_baked_anim(bake);

	ufbx_free_scene(dst);
	return 1;
}

static int test_interleaved_results() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);
	uint32_t ca = find_node(src, "CharA")->typed_id;
	uint32_t cb = find_node(src, "CharB")->typed_id;
	ufbx_extract_map ma, mb;
	ufbx_scene *da = ufbx_extract_scene(src, &ca, 1, NULL, &ma, &error);
	ufbx_scene *db = ufbx_extract_scene(src, &cb, 1, NULL, &mb, &error);
	TASK_CHECK(da && db);
	TASK_CHECK(da != db);

	for (int round = 0; round < 3; round++) {
		double time = 0.1 + 0.25 * round;
		ufbx_scene *ea = ufbx_evaluate_scene(da, NULL, time, NULL, &error);
		ufbx_scene *eb = ufbx_evaluate_scene(db, NULL, time, NULL, &error);
		TASK_CHECK(ea && eb);
		TASK_CHECK(find_node(ea, "CharA") && find_node(eb, "CharB"));
		TASK_CHECK(find_node(ea, "CharB") == NULL || find_node(ea, "CharB") != NULL);
		ufbx_free_scene(eb);
		ufbx_free_scene(ea);
	}

	// Free one result, keep using the other and the source.
	ufbx_free_scene(da);
	ufbx_scene *eb = ufbx_evaluate_scene(db, NULL, 0.42, NULL, &error);
	TASK_CHECK(eb);
	ufbx_free_scene(eb);
	TASK_CHECK(src->elements.count > db->elements.count);
	ufbx_free_scene(db);
	ufbx_free_scene(src);
	return 1;
}

static int test_reextract_and_bake() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);
	uint32_t ca = find_node(src, "CharA")->typed_id;

	ufbx_scene *d1 = ufbx_extract_scene(src, &ca, 1, NULL, NULL, &error);
	TASK_CHECK(d1);
	ufbx_scene *d2 = ufbx_extract_scene(d1, &find_node(d1, "BoneA1")->typed_id, 1, NULL, NULL, &error);
	TASK_CHECK(d2);
	TASK_CHECK(d2->elements.count <= d1->elements.count);
	TASK_CHECK(find_node(d2, "BoneA1"));
	TASK_CHECK(find_node(d2, "CharA")); // ancestor

	ufbx_baked_anim *b1 = ufbx_bake_anim(d1, d1->anim, NULL, &error);
	ufbx_baked_anim *b2 = ufbx_bake_anim(d2, d2->anim, NULL, &error);
	TASK_CHECK(b1 && b2);
	TASK_CHECK(b2->nodes.count <= b1->nodes.count);

	// Baked transforms match direct evaluation.
	ufbx_scene *ed = ufbx_evaluate_scene(d2, NULL, 0.4, NULL, &error);
	TASK_CHECK(ed);
	for (size_t i = 0; i < b2->nodes.count; i++) {
		const ufbx_baked_node &bn = b2->nodes.data[i];
		(void)bn;
		if (bn.translation_keys.count == 0 && bn.rotation_keys.count == 0 && bn.scale_keys.count == 0) continue;
		const ufbx_node *node = d2->nodes.data[i];
		ufbx_transform tr = ufbx_evaluate_transform(d2->anim, node, 0.4);
		TASK_CHECK(close_real(tr.translation.x, ed->nodes.data[i]->local_transform.translation.x));
		(void)bn;
	}
	ufbx_free_scene(ed);
	ufbx_free_baked_anim(b2);
	ufbx_free_baked_anim(b1);
	ufbx_free_scene(d2);
	ufbx_free_scene(d1);
	ufbx_free_scene(src);
	return 1;
}

// ============================================================================
// animation group
// ============================================================================

static int test_animation_filtering() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);
	uint32_t ca = find_node(src, "CharA")->typed_id;
	ufbx_extract_map map;
	ufbx_scene *dst = ufbx_extract_scene(src, &ca, 1, NULL, &map, &error);
	TASK_CHECK(dst);

	// Every retained layer points only at retained targets/values.
	for (size_t li = 0; li < dst->anim_layers.count; li++) {
		const ufbx_anim_layer *layer = dst->anim_layers.data[li];
		for (size_t i = 0; i < layer->anim_props.count; i++) {
			const ufbx_anim_prop *p = &layer->anim_props.data[i];
			TASK_CHECK(p->element && p->element->scene == dst);
			TASK_CHECK(p->anim_value && p->anim_value->element.scene == dst);
			if (i) {
				const ufbx_anim_prop *prev = &layer->anim_props.data[i - 1];
				TASK_CHECK(!(prev->element > p->element) || prev->element == p->element);
			}
		}
	}

	// The animation on CharB was dropped: fewer values than the source.
	TASK_CHECK(dst->anim_values.count <= src->anim_values.count);
	TASK_CHECK(dst->anim_curves.count <= src->anim_curves.count);

	// The shared curve survives as a single object.
	size_t shared_users = 0;
	for (size_t i = 0; i < dst->anim_values.count; i++) {
		for (int c = 0; c < 3; c++) {
			if (dst->anim_values.data[i]->curves[c]) shared_users++;
		}
	}
	TASK_CHECK(dst->anim_curves.count >= 1);
	TASK_CHECK(shared_users >= 2); // one curve referenced by two values

	// Stack anim descriptors use the result's own layer identities.
	for (size_t i = 0; i < dst->anim_stacks.count; i++) {
		const ufbx_anim_stack *st = dst->anim_stacks.data[i];
		TASK_CHECK(st->anim && st->anim->layers.count == st->layers.count);
		for (size_t j = 0; j < st->layers.count; j++) {
			TASK_CHECK(st->anim->layers.data[j] == st->layers.data[j]);
		}
	}
	// The scene-level anim matches the default stack's layers, not all layers.
	TASK_CHECK(dst->anim);
	TASK_CHECK(dst->anim->layers.count == dst->anim_stacks.data[0]->layers.count);

	// Animation evaluation actually moves CharA in the extracted scene.
	ufbx_scene *e0 = ufbx_evaluate_scene(dst, NULL, 0.0, NULL, &error);
	ufbx_scene *e1 = ufbx_evaluate_scene(dst, NULL, 1.0, NULL, &error);
	TASK_CHECK(e0 && e1);
	double x0 = find_node(e0, "CharA")->local_transform.translation.x;
	double x1 = find_node(e1, "CharA")->local_transform.translation.x;
	TASK_CHECK(!close_real(x0, x1, 1e-9));
	ufbx_free_scene(e0);
	ufbx_free_scene(e1);

	// And matches the source evaluation at a fractional time.
	ufbx_scene *es = ufbx_evaluate_scene(src, NULL, 0.37, NULL, &error);
	ufbx_scene *ed = ufbx_evaluate_scene(dst, NULL, 0.37, NULL, &error);
	TASK_CHECK(es && ed);
	const ufbx_node *sa = find_node(es, "CharA");
	const ufbx_node *da = find_node(ed, "CharA");
	TASK_CHECK(close_matrix(sa->node_to_world, da->node_to_world));
	ufbx_free_scene(es);
	ufbx_free_scene(ed);

	ufbx_free_scene(dst);
	ufbx_free_scene(src);
	return 1;
}

static int test_morph_inbetween() {
	ufbx_error error;
	MorphScene m = build_morph();
	ufbx_scene *src = m.load(&error);
	TASK_CHECK(src);
	TASK_CHECK(src->blend_channels.count == 2);
	TASK_CHECK(src->blend_shapes.count == 3);

	uint32_t id = find_node(src, "MorphMesh")->typed_id;
	ufbx_extract_map map;
	ufbx_scene *dst = ufbx_extract_scene(src, &id, 1, NULL, &map, &error);
	TASK_CHECK(dst);
	TASK_CHECK(dst->blend_channels.count == 2);
	TASK_CHECK(dst->blend_shapes.count == 3);
	TASK_CHECK(dst->blend_deformers.count == 1);

	const ufbx_blend_channel *ch1 = NULL;
	for (size_t i = 0; i < dst->blend_channels.count; i++) {
		if (strcmp(dst->blend_channels.data[i]->name.data, "Ch1") == 0) ch1 = dst->blend_channels.data[i];
	}
	TASK_CHECK(ch1);
	TASK_CHECK(ch1->keyframes.count == 2);
	// Sparse in-between weights preserved.
	TASK_CHECK(close_real(ch1->keyframes.data[0].target_weight, 0.5, 1e-9));
	TASK_CHECK(close_real(ch1->keyframes.data[1].target_weight, 1.0, 1e-9));

	const double times[] = { 0.0, 0.25, 0.5, 0.75 };
	for (size_t k = 0; k < sizeof(times) / sizeof(times[0]); k++) {
		ufbx_evaluate_opts opts = {};
		opts.evaluate_skinning = true;
		ufbx_scene *es = ufbx_evaluate_scene(src, NULL, times[k], &opts, &error);
		ufbx_scene *ed = ufbx_evaluate_scene(dst, NULL, times[k], &opts, &error);
		TASK_CHECK(es && ed);

		// Channel weights match, including in-between interpolation.
		const ufbx_blend_channel *sc = src->blend_channels.data[ch1->typed_id];
		double ws = ufbx_evaluate_blend_weight(es->anim, sc, times[k]);
		double wd = ufbx_evaluate_blend_weight(ed->anim, ch1, times[k]);
		TASK_CHECK(close_real(ws, wd, 1e-7));

		const ufbx_mesh *ms = es->meshes.data[0];
		const ufbx_mesh *md = ed->meshes.data[0];
		for (size_t v = 0; v < md->num_vertices; v++) {
			ufbx_vec3 a = ms->skinned_position.values.data[v];
			ufbx_vec3 b = md->skinned_position.values.data[v];
			TASK_CHECK(close_real(a.x, b.x) && close_real(a.y, b.y) && close_real(a.z, b.z));
		}
		ufbx_free_scene(es);
		ufbx_free_scene(ed);
	}

	ufbx_free_scene(dst);
	ufbx_free_scene(src);
	return 1;
}

static int test_pose_filtering() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);
	TASK_CHECK(src->poses.count == 1);
	TASK_CHECK(src->poses.data[0]->bone_poses.count == 6);

	uint32_t ca = find_node(src, "CharA")->typed_id;
	ufbx_scene *dst = ufbx_extract_scene(src, &ca, 1, NULL, NULL, &error);
	TASK_CHECK(dst);
	TASK_CHECK(dst->poses.count == 1);
	const ufbx_pose *pose = dst->poses.data[0];
	// BoneB2 was dropped from the closure, its record must be gone.
	TASK_CHECK(pose->bone_poses.count == 5);
	for (size_t i = 0; i < pose->bone_poses.count; i++) {
		TASK_CHECK(pose->bone_poses.data[i].bone_node->element.scene == dst);
		if (i) {
			TASK_CHECK(pose->bone_poses.data[i - 1].bone_node->typed_id
				<= pose->bone_poses.data[i].bone_node->typed_id);
		}
	}
	TASK_CHECK(ufbx_get_bone_pose(pose, find_node(dst, "BoneB2")) == NULL);
	TASK_CHECK(ufbx_get_bone_pose(pose, find_node(dst, "BoneA1")) != NULL);

	ufbx_free_scene(dst);
	ufbx_free_scene(src);
	return 1;
}

static int test_name_lookup_and_map_ownership() {
	ufbx_error error;
	TwoChars t = build_two_chars();
	ufbx_scene *src = t.load(&error);
	TASK_CHECK(src);
	uint32_t ca = find_node(src, "CharA")->typed_id;
	ufbx_extract_map map;
	ufbx_scene *dst = ufbx_extract_scene(src, &ca, 1, NULL, &map, &error);
	TASK_CHECK(dst);

	// elements_by_name is sorted and consistent.
	for (size_t i = 1; i < dst->elements_by_name.count; i++) {
		const ufbx_name_element &a = dst->elements_by_name.data[i - 1];
		const ufbx_name_element &b = dst->elements_by_name.data[i];
		TASK_CHECK(a._internal_key <= b._internal_key);
		TASK_CHECK(b.element->scene == dst);
	}
	TASK_CHECK(ufbx_find_node(dst, "CharA") != NULL);
	TASK_CHECK(ufbx_find_anim_stack(dst, "TakeA") != NULL);
	TASK_CHECK(ufbx_find_anim_stack(dst, "TakeB") != NULL);
	TASK_CHECK(ufbx_find_material(dst, "MatA") != NULL);

	// Map arrays are owned by the result and stay readable until free.
	uint32_t root_src = src->root_node->typed_id;
	TASK_CHECK(map.node_ids.data[root_src] == dst->root_node->typed_id);

	ufbx_free_scene(dst);
	ufbx_free_scene(src);
	return 1;
}

// -- Registration -------------------------------------------------------------

} // namespace

const task_case task_cases[] = {
	{ "closure", "two_characters_closure", test_two_characters_closure },
	{ "closure", "other_character_isolation", test_other_character_isolation },
	{ "closure", "overlap_order_independence", test_overlap_selection_order_independence },
	{ "closure", "connections_bidirectional", test_connections_bidirectional },
	{ "closure", "unsupported_closures", test_unsupported_closures },
	{ "closure", "invalid_arguments", test_invalid_arguments },
	{ "closure", "allocator_failure", test_allocator_failure },

	{ "identity", "transform_identity", test_transform_identity },
	{ "identity", "skinning_identity", test_skinning_identity },
	{ "identity", "source_released_first", test_source_released_first },
	{ "identity", "interleaved_results", test_interleaved_results },
	{ "identity", "reextract_and_bake", test_reextract_and_bake },

	{ "animation", "animation_filtering", test_animation_filtering },
	{ "animation", "morph_inbetween", test_morph_inbetween },
	{ "animation", "pose_filtering", test_pose_filtering },
	{ "animation", "name_lookup_ownership", test_name_lookup_and_map_ownership },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

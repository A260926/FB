// Target tests for ufbx_extract_scene(): closure, identity and animation.
//
// Cases are registered in `task_cases[]` and run by task_support/driver.c.
// This file intentionally does not define `main`.

#include "ufbx.h"
#include "task_support/check.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// -- Fixture -----------------------------------------------------------------
//
// A small ASCII FBX with two unrelated characters:
//  * CharA: HipA -> SpineA -> { BodyA(mesh, skinned+blended), ArmA }
//  * CharB: HipB -> BodyB(mesh) and ExtraB (unrelated)
//  * A single shared mesh geometry is instanced by BodyA and BodyB.
//  * The skin clusters reference HipA/SpineA (same subtree).
//  * Blend shapes contain a sparse intermediate morph ("MorphMid", target 0.5)
//    and a full morph ("MorphFull").
//  * The animation layer animates HipA translation, SpineA rotation and the
//    MorphMid deform percent.

static const char target_fbx[] =
	"; FBX 7.4.0 project file\n"
	"FBXHeaderExtension: { FBXHeaderVersion: 1003\n"
	" FBXVersion: 7400\n"
	"}\n"
	"Objects: {\n"
	" NodeAttribute: 900, \"NodeAttribute::HipA\", \"LimbNode\" { TypeFlags: \"Skeleton\"\n"
	"  Properties70: { P: \"Size\", \"double\", \"Number\", \"\", 4\n"
	"  }\n"
	" }\n"
	" NodeAttribute: 901, \"NodeAttribute::SpineA\", \"LimbNode\" { TypeFlags: \"Skeleton\"\n"
	"  Properties70: { P: \"Size\", \"double\", \"Number\", \"\", 4\n"
	"  }\n"
	" }\n"
	" NodeAttribute: 902, \"NodeAttribute::ArmA\", \"LimbNode\" { TypeFlags: \"Skeleton\"\n"
	"  Properties70: { P: \"Size\", \"double\", \"Number\", \"\", 2\n"
	"  }\n"
	" }\n"
	" NodeAttribute: 903, \"NodeAttribute::HipB\", \"LimbNode\" { TypeFlags: \"Skeleton\"\n"
	"  Properties70: { P: \"Size\", \"double\", \"Number\", \"\", 4\n"
	"  }\n"
	" }\n"
	" Model: 100, \"Model::CharA\", \"Null\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 1, 0, 0\n"
	" } }\n"
	" Model: 101, \"Model::HipA\", \"LimbNode\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 1, 0\n"
	"  P: \"Lcl Rotation\", \"Lcl Rotation\", \"\", \"A\", 0, 0, 10\n"
	" } }\n"
	" Model: 102, \"Model::SpineA\", \"LimbNode\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 1, 0\n"
	" } }\n"
	" Model: 103, \"Model::BodyA\", \"Mesh\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 0, 0\n"
	"  P: \"RotationPivot\", \"Vector3D\", \"Vector\", \"\", 0.5, 0, 0\n"
	" } }\n"
	" Model: 104, \"Model::ArmA\", \"LimbNode\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 1, 0, 0\n"
	" } }\n"
	" Model: 200, \"Model::CharB\", \"Null\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", -1, 0, 0\n"
	" } }\n"
	" Model: 201, \"Model::HipB\", \"LimbNode\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 1, 0\n"
	" } }\n"
	" Model: 202, \"Model::BodyB\", \"Mesh\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 0, 0\n"
	" } }\n"
	" Model: 203, \"Model::ExtraB\", \"Null\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 0, 2\n"
	" } }\n"
	" Geometry: 300, \"Geometry::BodyGeo\", \"Mesh\" {\n"
	"  Vertices: *12 { a: 0,0,0,1,0,0,0,1,0,0,0,1 }\n"
	"  PolygonVertexIndex: *12 { a: 0,1,-3,0,1,-4,0,2,-4,1,2,-4 }\n"
	" }\n"
	" Geometry: 301, \"Geometry::ShapeGeo\", \"Shape\" {\n"
	"  Vertices: *6 {\n"
	"   a: 0,0,0,0.2,0,0\n"
	"  }\n"
	"  Indexes: *2 {\n"
	"   a: 0,2\n"
	"  }\n"
	"  Normals: *6 {\n"
	"   a: 0,0,0,0,0,0\n"
	"  }\n"
	" }\n"
	" Material: 400, \"Material::Mat\", \"\" { ShadingModel: \"lambert\"\n"
	"  Properties70: { P: \"DiffuseColor\", \"Color\", \"\", \"A\", 0.5, 0.5, 0.5\n"
	"  }\n"
	" }\n"
	" Deformer: 500, \"Deformer::SkinA\", \"Skin\" { SkinningType: \"Linear\"\n"
	" }\n"
	" Deformer: 501, \"SubDeformer::ClusterHipA\", \"Cluster\" {\n"
	"  Indexes: *4 { a: 0,1,2,3 }\n"
	"  Weights: *4 { a: 1,0.5,0,0 }\n"
	"  Transform: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
	"  TransformLink: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
	" }\n"
	" Deformer: 502, \"SubDeformer::ClusterSpineA\", \"Cluster\" {\n"
	"  Indexes: *4 { a: 0,1,2,3 }\n"
	"  Weights: *4 { a: 0,0,1,1 }\n"
	"  Transform: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
	"  TransformLink: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
	" }\n"
	" Deformer: 510, \"Deformer::BlendA\", \"BlendShape\" {\n"
	" }\n"
	" Deformer: 511, \"SubDeformer::MorphMid\", \"BlendShapeChannel\" { DeformPercent: 50\n"
	"  FullWeights: *1 { a: 50 }\n"
	" }\n"
	" Deformer: 512, \"SubDeformer::MorphFull\", \"BlendShapeChannel\" { DeformPercent: 100\n"
	"  FullWeights: *1 { a: 100 }\n"
	" }\n"
	" Geometry: 302, \"Geometry::ShapeFull\", \"Shape\" {\n"
	"  Vertices: *6 {\n"
	"   a: 0,0,0,0,0,0.3\n"
	"  }\n"
	"  Indexes: *2 {\n"
	"   a: 1,3\n"
	"  }\n"
	"  Normals: *6 {\n"
	"   a: 0,0,0,0,0,0\n"
	"  }\n"
	" }\n"
	" Pose: 600, \"Pose::BindA\", \"BindPose\" {\n"
	"  Type: \"BindPose\"\n"
	"  NbPoseNodes: 2\n"
	"  PoseNode: { Node: 100 Matrix: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 1,0,0,1 } }\n"
	"  PoseNode: { Node: 101 Matrix: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,1,0,1 } }\n"
	" }\n"
	" AnimationStack: 700, \"AnimStack::Take\", \"\" {\n"
	"  Properties70: { P: \"LocalStart\", \"KTime\", \"Time\", \"\", 0\n"
	"   P: \"LocalStop\", \"KTime\", \"Time\", \"\", 15395386000\n"
	"  }\n"
	" }\n"
	" AnimationLayer: 701, \"AnimLayer::Base\", \"\" {\n"
	" }\n"
	" AnimationCurveNode: 710, \"AnimCurveNode::T\", \"\" {\n"
	"  Properties70: { P: \"d|X\", \"Number\", \"\", \"A\", 1\n"
	"   P: \"d|Y\", \"Number\", \"\", \"A\", 0\n"
	"   P: \"d|Z\", \"Number\", \"\", \"A\", 0\n"
	"  }\n"
	" }\n"
	" AnimationCurve: 720, \"AnimCurve::\", \"\" {\n"
	"  Default: 0\n"
	"  KeyVer: 4009\n"
	"  KeyTime: *2 { a: 0,15395386000 }\n"
	"  KeyValueFloat: *2 { a: 1,3 }\n"
	"  KeyAttrFlags: *2 { a: 1032,1032 }\n"
	"  KeyAttrDataFloat: *8 { a: 0,0,218434821,0, 0,0,218434821,0 }\n"
	"  KeyAttrRefCount: *2 { a: 1,1 }\n"
	" }\n"
	" AnimationCurveNode: 711, \"AnimCurveNode::R\", \"\" {\n"
	"  Properties70: { P: \"d|X\", \"Number\", \"\", \"A\", 0\n"
	"   P: \"d|Y\", \"Number\", \"\", \"A\", 0\n"
	"   P: \"d|Z\", \"Number\", \"\", \"A\", 0\n"
	"  }\n"
	" }\n"
	" AnimationCurve: 721, \"AnimCurve::\", \"\" {\n"
	"  Default: 0\n"
	"  KeyVer: 4009\n"
	"  KeyTime: *2 { a: 0,15395386000 }\n"
	"  KeyValueFloat: *2 { a: 0,40 }\n"
	"  KeyAttrFlags: *2 { a: 1032,1032 }\n"
	"  KeyAttrDataFloat: *8 { a: 0,0,218434821,0, 0,0,218434821,0 }\n"
	"  KeyAttrRefCount: *2 { a: 1,1 }\n"
	" }\n"
	" AnimationCurveNode: 712, \"AnimCurveNode::DeformPercent\", \"\" {\n"
	"  Properties70: { P: \"d|DeformPercent\", \"Number\", \"\", \"A\", 0\n"
	"  }\n"
	" }\n"
	" AnimationCurve: 722, \"AnimCurve::\", \"\" {\n"
	"  Default: 0\n"
	"  KeyVer: 4009\n"
	"  KeyTime: *2 { a: 0,15395386000 }\n"
	"  KeyValueFloat: *2 { a: 0,100 }\n"
	"  KeyAttrFlags: *2 { a: 1032,1032 }\n"
	"  KeyAttrDataFloat: *8 { a: 0,0,218434821,0, 0,0,218434821,0 }\n"
	"  KeyAttrRefCount: *2 { a: 1,1 }\n"
	" }\n"
	"}\n"
	"Connections: {\n"
	" C: \"OO\", 100, 0\n"
	" C: \"OO\", 101, 100\n"
	" C: \"OO\", 102, 101\n"
	" C: \"OO\", 103, 102\n"
	" C: \"OO\", 104, 102\n"
	" C: \"OO\", 200, 0\n"
	" C: \"OO\", 201, 200\n"
	" C: \"OO\", 202, 201\n"
	" C: \"OO\", 203, 200\n"
	" C: \"OO\", 300, 103\n"
	" C: \"OO\", 300, 202\n"
	" C: \"OO\", 301, 511\n"
	" C: \"OO\", 302, 512\n"
	" C: \"OO\", 400, 103\n"
	" C: \"OO\", 500, 300\n"
	" C: \"OO\", 501, 500\n"
	" C: \"OO\", 502, 500\n"
	" C: \"OO\", 101, 501\n"
	" C: \"OO\", 102, 502\n"
	" C: \"OO\", 510, 300\n"
	" C: \"OO\", 511, 510\n"
	" C: \"OO\", 512, 510\n"
	" C: \"OO\", 701, 700\n"
	" C: \"OO\", 710, 701\n"
	" C: \"OO\", 711, 701\n"
	" C: \"OO\", 712, 701\n"
	" C: \"OP\", 710, 101, \"Lcl Translation\"\n"
	" C: \"OP\", 711, 102, \"Lcl Rotation\"\n"
	" C: \"OP\", 712, 511, \"DeformPercent\"\n"
	" C: \"OP\", 720, 710, \"d|X\"\n"
	" C: \"OP\", 721, 711, \"d|Z\"\n"
	" C: \"OP\", 722, 712, \"d|DeformPercent\"\n"
	" C: \"OO\", 900, 101\n"
	" C: \"OO\", 901, 102\n"
	" C: \"OO\", 902, 104\n"
	" C: \"OO\", 903, 201\n"
	"}\n";

// -- Helpers -----------------------------------------------------------------

static ufbx_scene *load_fixture(ufbx_error *error)
{
	return ufbx_load_memory(target_fbx, sizeof(target_fbx) - 1, NULL, error);
}

static int nearly_equal_real(double a, double b, double eps)
{
	return fabs(a - b) <= eps;
}

static int matrix_equals(const ufbx_matrix *a, const ufbx_matrix *b, double eps)
{
	const double *pa = (const double *)a;
	const double *pb = (const double *)b;
	for (size_t i = 0; i < 12; i++) {
		if (!nearly_equal_real(pa[i], pb[i], eps)) return 0;
	}
	return 1;
}

// -- Closure tests -----------------------------------------------------------

static int test_closure_two_characters(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);

	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	ufbx_node *char_b = ufbx_find_node(src, "CharB");
	ufbx_node *body_a = ufbx_find_node(src, "BodyA");
	ufbx_node *extra_b = ufbx_find_node(src, "ExtraB");
	TASK_CHECK(char_a && char_b && body_a && extra_b);

	uint32_t id = char_a->typed_id;
	ufbx_extract_map map = { 0 };
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, &map, &error);
	TASK_CHECK(res != NULL);

	// Extracting CharA retains its whole subtree but nothing of CharB.
	TASK_CHECK(ufbx_find_node(res, "CharA") != NULL);
	TASK_CHECK(ufbx_find_node(res, "HipA") != NULL);
	TASK_CHECK(ufbx_find_node(res, "SpineA") != NULL);
	TASK_CHECK(ufbx_find_node(res, "BodyA") != NULL);
	TASK_CHECK(ufbx_find_node(res, "ArmA") != NULL);
	TASK_CHECK(ufbx_find_node(res, "CharB") == NULL);
	TASK_CHECK(ufbx_find_node(res, "HipB") == NULL);
	TASK_CHECK(ufbx_find_node(res, "BodyB") == NULL);
	TASK_CHECK(ufbx_find_node(res, "ExtraB") == NULL);

	// Root must always be retained.
	TASK_CHECK(res->root_node != NULL);
	TASK_CHECK(ufbx_find_node(res, "") != NULL);

	// The shared mesh geometry is retained (single object), materials and
	// deformers of the retained mesh come along.
	TASK_CHECK(res->meshes.count == 1);
	TASK_CHECK(res->materials.count == 1);
	TASK_CHECK(res->skin_deformers.count == 1);
	TASK_CHECK(res->skin_clusters.count == 2);
	TASK_CHECK(res->blend_deformers.count == 1);
	TASK_CHECK(res->blend_channels.count == 2);
	TASK_CHECK(res->blend_shapes.count == 2);

	// Retaining a shared mesh must not pull in the unrelated instance BodyB.
	ufbx_mesh *mesh = res->meshes.data[0];
	TASK_CHECK(mesh->instances.count == 1);
	TASK_CHECK(mesh->instances.data[0] == ufbx_find_node(res, "BodyA"));

	// Pose filtered to retained nodes.
	TASK_CHECK(res->poses.count == 1);
	TASK_CHECK(res->poses.data[0]->bone_poses.count == 2);
	for (size_t i = 0; i < res->poses.data[0]->bone_poses.count; i++) {
		ufbx_node *bone = res->poses.data[0]->bone_poses.data[i].bone_node;
		TASK_CHECK(bone != NULL);
		TASK_CHECK(bone->element.scene == res);
	}

	// Animation containers retained, but only targeted values/curves kept.
	TASK_CHECK(res->anim_stacks.count == 1);
	TASK_CHECK(res->anim_layers.count == 1);
	TASK_CHECK(res->anim_stacks.data[0]->anim == res->anim);
	TASK_CHECK(res->anim_layers.data[0]->anim != NULL);
	ufbx_anim_layer *layer = res->anim_layers.data[0];
	TASK_CHECK(layer->anim_props.count == 3);
	TASK_CHECK(layer->anim_values.count == 3);
	TASK_CHECK(res->anim_curves.count == 3);
	for (size_t i = 0; i < layer->anim_props.count; i++) {
		ufbx_anim_prop *prop = &layer->anim_props.data[i];
		TASK_CHECK(prop->element != NULL);
		TASK_CHECK(prop->element->scene == res);
		TASK_CHECK(prop->anim_value != NULL);
		TASK_CHECK(prop->anim_value->element.scene == res);
		TASK_CHECK(prop->element->element_id < res->elements.count);
	}

	// Extracting CharB keeps the shared mesh, which through its skin clusters
	// reaches CharA's bones, so the animation targets remain by closure.
	uint32_t id_b = char_b->typed_id;
	ufbx_extract_map map_b = { 0 };
	ufbx_scene *res_b = ufbx_extract_scene(src, &id_b, 1, NULL, &map_b, &error);
	TASK_CHECK(res_b != NULL);
	TASK_CHECK(ufbx_find_node(res_b, "HipA") != NULL);
	ufbx_anim_layer *layer_b = res_b->anim_layers.data[0];
	TASK_CHECK(layer_b->anim_props.count == 3);

	// Extracting a leaf with no mesh and no skin must keep the animation
	// containers but filter away every unrelated animated property.
	ufbx_node *extra_b_leaf = ufbx_find_node(src, "ExtraB");
	uint32_t id_extra = extra_b_leaf->typed_id;
	ufbx_extract_map map_extra = { 0 };
	ufbx_scene *res_extra = ufbx_extract_scene(src, &id_extra, 1, NULL, &map_extra, &error);
	TASK_CHECK(res_extra != NULL);
	TASK_CHECK(res_extra->anim_stacks.count == 1);
	TASK_CHECK(res_extra->anim_layers.count == 1);
	TASK_CHECK(res_extra->anim_layers.data[0]->anim_props.count == 0);
	TASK_CHECK(res_extra->anim_layers.data[0]->anim_values.count == 0);
	TASK_CHECK(res_extra->anim_curves.count == 0);
	TASK_CHECK(res_extra->elements.count < src->elements.count);

	ufbx_free_scene(res_extra);
	ufbx_free_scene(res_b);
	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

static int test_closure_shared_mesh_instance(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);

	ufbx_node *body_a = ufbx_find_node(src, "BodyA");
	TASK_CHECK(body_a != NULL);
	TASK_CHECK(body_a->mesh->instances.count == 2);

	uint32_t id = body_a->typed_id;
	ufbx_extract_map map = { 0 };
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, &map, &error);
	TASK_CHECK(res != NULL);

	// Selecting only BodyA keeps its ancestors but not siblings or CharB.
	TASK_CHECK(ufbx_find_node(res, "BodyA") != NULL);
	TASK_CHECK(ufbx_find_node(res, "SpineA") != NULL);
	TASK_CHECK(ufbx_find_node(res, "ArmA") == NULL);
	TASK_CHECK(ufbx_find_node(res, "CharB") == NULL);

	// Only the retained instance of the shared mesh remains.
	ufbx_mesh *mesh = res->meshes.data[0];
	TASK_CHECK(mesh->instances.count == 1);
	TASK_CHECK(mesh->instances.data[0]->name.data == ufbx_find_node(res, "BodyA")->name.data);

	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

static int test_closure_ownership_and_dense_ids(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);

	size_t src_element_count = src->elements.count;
	size_t src_node_count = src->nodes.count;

	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	uint32_t id = char_a->typed_id;
	ufbx_extract_map map = { 0 };
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, &map, &error);
	TASK_CHECK(res != NULL);

	// Map sizes follow the source.
	TASK_CHECK(map.element_ids.count == src_element_count);
	TASK_CHECK(map.node_ids.count == src_node_count);
	TASK_CHECK(map.element_ids.data != NULL);
	TASK_CHECK(map.node_ids.data != NULL);

	// element_id dense and in source order; typed_id dense per type.
	for (size_t i = 0; i < res->elements.count; i++) {
		ufbx_element *elem = res->elements.data[i];
		TASK_CHECK(elem->element_id == i);
		TASK_CHECK(elem->scene == res);
	}
	for (size_t t = 0; t < UFBX_ELEMENT_TYPE_COUNT; t++) {
		ufbx_element_list list = res->elements_by_type[t];
		TASK_CHECK(list.count == 0 || list.data != NULL);
		for (size_t i = 0; i < list.count; i++) {
			TASK_CHECK(list.data[i]->typed_id == i);
			TASK_CHECK(list.data[i]->type == (ufbx_element_type)t);
		}
	}

	// Map results agree with dense IDs and unmapped entries are UINT32_MAX.
	for (size_t i = 0; i < src_element_count; i++) {
		uint32_t mapped = map.element_ids.data[i];
		if (mapped == UINT32_MAX) {
			// The source element must not be present in the result.
			ufbx_element *src_elem = src->elements.data[i];
			for (size_t j = 0; j < res->elements.count; j++) {
				TASK_CHECK(res->elements.data[j] != src_elem);
			}
		} else {
			TASK_CHECK(mapped < res->elements.count);
			TASK_CHECK(res->elements.data[mapped]->name.data == src->elements.data[i]->name.data);
		}
	}
	for (size_t i = 0; i < src_node_count; i++) {
		uint32_t mapped = map.node_ids.data[i];
		if (mapped == UINT32_MAX) {
			TASK_CHECK(ufbx_find_node(res, src->nodes.data[i]->name.data) == NULL || src->nodes.data[i]->is_root);
		} else {
			TASK_CHECK(mapped < res->nodes.count);
		}
	}

	// All outward pointers must reference result elements.
	for (size_t i = 0; i < res->nodes.count; i++) {
		ufbx_node *node = res->nodes.data[i];
		if (node->parent) TASK_CHECK(node->parent->element.scene == res);
		for (size_t c = 0; c < node->children.count; c++) {
			TASK_CHECK(node->children.data[c]->parent == node);
		}
		for (size_t a = 0; a < node->all_attribs.count; a++) {
			TASK_CHECK(node->all_attribs.data[a]->scene == res);
		}
		if (node->attrib) TASK_CHECK(node->attrib->scene == res);
		if (node->mesh) TASK_CHECK(node->mesh->element.scene == res);
		if (node->bone) TASK_CHECK(node->bone->element.scene == res);
		if (node->geometry_transform_helper) TASK_CHECK(node->geometry_transform_helper->element.scene == res);
		if (node->scale_helper) TASK_CHECK(node->scale_helper->element.scene == res);
		if (node->inherit_scale_node) TASK_CHECK(node->inherit_scale_node->element.scene == res);
		if (node->bind_pose) TASK_CHECK(node->bind_pose->element.scene == res);
	}
	for (size_t i = 0; i < res->meshes.count; i++) {
		ufbx_mesh *mesh = res->meshes.data[i];
		for (size_t k = 0; k < mesh->instances.count; k++) TASK_CHECK(mesh->instances.data[k]->element.scene == res);
		for (size_t k = 0; k < mesh->materials.count; k++) TASK_CHECK(mesh->materials.data[k]->element.scene == res);
		for (size_t k = 0; k < mesh->skin_deformers.count; k++) TASK_CHECK(mesh->skin_deformers.data[k]->element.scene == res);
		for (size_t k = 0; k < mesh->blend_deformers.count; k++) TASK_CHECK(mesh->blend_deformers.data[k]->element.scene == res);
	}
	for (size_t i = 0; i < res->skin_deformers.count; i++) {
		ufbx_skin_deformer *skin = res->skin_deformers.data[i];
		for (size_t k = 0; k < skin->clusters.count; k++) TASK_CHECK(skin->clusters.data[k]->element.scene == res);
	}
	for (size_t i = 0; i < res->skin_clusters.count; i++) {
		ufbx_skin_cluster *cluster = res->skin_clusters.data[i];
		TASK_CHECK(cluster->bone_node != NULL);
		TASK_CHECK(cluster->bone_node->element.scene == res);
	}
	for (size_t i = 0; i < res->blend_deformers.count; i++) {
		ufbx_blend_deformer *blend = res->blend_deformers.data[i];
		for (size_t k = 0; k < blend->channels.count; k++) TASK_CHECK(blend->channels.data[k]->element.scene == res);
	}
	for (size_t i = 0; i < res->blend_channels.count; i++) {
		ufbx_blend_channel *channel = res->blend_channels.data[i];
		for (size_t k = 0; k < channel->keyframes.count; k++) {
			TASK_CHECK(channel->keyframes.data[k].shape != NULL);
			TASK_CHECK(channel->keyframes.data[k].shape->element.scene == res);
		}
		if (channel->target_shape) TASK_CHECK(channel->target_shape->element.scene == res);
	}
	for (size_t i = 0; i < res->anim_values.count; i++) {
		for (size_t k = 0; k < 3; k++) {
			if (res->anim_values.data[i]->curves[k]) TASK_CHECK(res->anim_values.data[i]->curves[k]->element.scene == res);
		}
	}
	for (size_t i = 0; i < res->anim_stacks.count; i++) {
		ufbx_anim_stack *stack = res->anim_stacks.data[i];
		for (size_t k = 0; k < stack->layers.count; k++) TASK_CHECK(stack->layers.data[k]->element.scene == res);
		TASK_CHECK(stack->anim != NULL);
	}
	for (size_t i = 0; i < res->anim_layers.count; i++) {
		ufbx_anim_layer *layer = res->anim_layers.data[i];
		for (size_t k = 0; k < layer->anim_values.count; k++) TASK_CHECK(layer->anim_values.data[k]->element.scene == res);
		for (size_t k = 0; k < layer->anim_props.count; k++) {
			TASK_CHECK(layer->anim_props.data[k].element->scene == res);
			TASK_CHECK(layer->anim_props.data[k].anim_value->element.scene == res);
		}
	}

	// Both ends of every connection are result elements.
	for (size_t i = 0; i < res->connections_src.count; i++) {
		ufbx_connection *c = &res->connections_src.data[i];
		TASK_CHECK(c->src->scene == res);
		TASK_CHECK(c->dst->scene == res);
	}
	for (size_t i = 0; i < res->connections_dst.count; i++) {
		ufbx_connection *c = &res->connections_dst.data[i];
		TASK_CHECK(c->src->scene == res);
		TASK_CHECK(c->dst->scene == res);
	}

	// Name lookup by name/type.
	ufbx_node *found = ufbx_find_node(res, "SpineA");
	TASK_CHECK(found != NULL);
	TASK_CHECK(found->element.scene == res);
	TASK_CHECK(ufbx_find_element(res, UFBX_ELEMENT_MATERIAL, "Mat") != NULL);
	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

static int test_closure_ordering_and_names(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);
	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	uint32_t id = char_a->typed_id;
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, NULL, &error);
	TASK_CHECK(res != NULL);

	// Connections sorted by (src, src_prop, dst_prop) and (dst, dst_prop, src_prop).
	for (size_t i = 1; i < res->connections_src.count; i++) {
		ufbx_connection *a = &res->connections_src.data[i - 1];
		ufbx_connection *b = &res->connections_src.data[i];
		if (a->src == b->src) {
			int cmp = strcmp(a->src_prop.data, b->src_prop.data);
			TASK_CHECK(cmp < 0 || (cmp == 0 && strcmp(a->dst_prop.data, b->dst_prop.data) <= 0));
		}
	}
	for (size_t i = 1; i < res->connections_dst.count; i++) {
		ufbx_connection *a = &res->connections_dst.data[i - 1];
		ufbx_connection *b = &res->connections_dst.data[i];
		if (a->dst == b->dst) {
			int cmp = strcmp(a->dst_prop.data, b->dst_prop.data);
			TASK_CHECK(cmp < 0 || (cmp == 0 && strcmp(a->src_prop.data, b->src_prop.data) <= 0));
		}
	}

	// elements_by_name sorted by (name key, name, type).
	for (size_t i = 1; i < res->elements_by_name.count; i++) {
		ufbx_name_element *a = &res->elements_by_name.data[i - 1];
		ufbx_name_element *b = &res->elements_by_name.data[i];
		if (a->_internal_key == b->_internal_key) {
			int cmp = strcmp(a->name.data, b->name.data);
			TASK_CHECK(cmp < 0 || (cmp == 0 && a->type <= b->type));
		} else {
			TASK_CHECK(a->_internal_key < b->_internal_key);
		}
	}

	// node/children order and structure mirror the source.
	ufbx_node *res_spine = ufbx_find_node(res, "SpineA");
	ufbx_node *res_body = ufbx_find_node(res, "BodyA");
	ufbx_node *res_arm = ufbx_find_node(res, "ArmA");
	TASK_CHECK(res_spine->children.count == 2);
	TASK_CHECK(res_spine->children.data[0] == res_body);
	TASK_CHECK(res_spine->children.data[1] == res_arm);
	TASK_CHECK(res_body->parent == res_spine);

	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

static int test_closure_repeat_and_overlap(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);
	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	ufbx_node *body_a = ufbx_find_node(src, "BodyA");
	uint32_t single[1] = { char_a->typed_id };
	// Overlapping selections: BodyA is a descendant of CharA so the sets coincide.
	uint32_t many[5] = { body_a->typed_id, char_a->typed_id, body_a->typed_id, char_a->typed_id, body_a->typed_id };

	ufbx_extract_map map_single = { 0 }, map_many = { 0 };
	ufbx_scene *res_single = ufbx_extract_scene(src, single, 1, NULL, &map_single, &error);
	TASK_CHECK(res_single != NULL);
	ufbx_scene *res_many = ufbx_extract_scene(src, many, 5, NULL, &map_many, &error);
	TASK_CHECK(res_many != NULL);

	TASK_CHECK(res_single->elements.count == res_many->elements.count);
	TASK_CHECK(res_single->nodes.count == res_many->nodes.count);
	for (size_t i = 0; i < map_single.element_ids.count; i++) {
		TASK_CHECK(map_single.element_ids.data[i] == map_many.element_ids.data[i]);
	}
	for (size_t i = 0; i < map_single.node_ids.count; i++) {
		TASK_CHECK(map_single.node_ids.data[i] == map_many.node_ids.data[i]);
	}
	// Reverse input order yields the same mapping.
	uint32_t reversed[5] = { char_a->typed_id, body_a->typed_id, char_a->typed_id, body_a->typed_id, char_a->typed_id };
	ufbx_extract_map map_rev = { 0 };
	ufbx_scene *res_rev = ufbx_extract_scene(src, reversed, 5, NULL, &map_rev, &error);
	TASK_CHECK(res_rev != NULL);
	for (size_t i = 0; i < map_rev.element_ids.count; i++) {
		TASK_CHECK(map_rev.element_ids.data[i] == map_many.element_ids.data[i]);
	}

	ufbx_free_scene(res_rev);
	ufbx_free_scene(res_many);
	ufbx_free_scene(res_single);
	ufbx_free_scene(src);
	return 0;
}

static int test_closure_failures(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);
	ufbx_node *char_a = ufbx_find_node(src, "CharA");

	ufbx_extract_map sentinel;
	memset(&sentinel, 0x5a, sizeof(sentinel));
	uint32_t invalid = (uint32_t)src->nodes.count + 10;

	// Invalid node id.
	ufbx_extract_map map = sentinel;
	TASK_CHECK(ufbx_extract_scene(src, &invalid, 1, NULL, &map, &error) == NULL);
	TASK_CHECK(error.description.data != NULL);
	TASK_CHECK(!memcmp(&map, &sentinel, sizeof(map)));

	// Empty selection.
	map = sentinel;
	TASK_CHECK(ufbx_extract_scene(src, NULL, 0, NULL, &map, &error) == NULL);
	TASK_CHECK(!memcmp(&map, &sentinel, sizeof(map)));

	// NULL node array with non-zero count.
	map = sentinel;
	TASK_CHECK(ufbx_extract_scene(src, NULL, 3, NULL, &map, &error) == NULL);
	TASK_CHECK(!memcmp(&map, &sentinel, sizeof(map)));

	// Invalid options (reserved != 0).
	ufbx_extract_opts bad_opts = { 0 };
	bad_opts.reserved = 1;
	map = sentinel;
	TASK_CHECK(ufbx_extract_scene(src, &char_a->typed_id, 1, &bad_opts, &map, &error) == NULL);
	TASK_CHECK(!memcmp(&map, &sentinel, sizeof(map)));

	// Result allocation failure.
	ufbx_extract_opts fail_opts = { 0 };
	fail_opts.result_allocator.allocation_limit = 1;
	map = sentinel;
	TASK_CHECK(ufbx_extract_scene(src, &char_a->typed_id, 1, &fail_opts, &map, &error) == NULL);
	TASK_CHECK(error.type == UFBX_ERROR_ALLOCATION_LIMIT || error.type == UFBX_ERROR_OUT_OF_MEMORY || error.type == UFBX_ERROR_MEMORY_LIMIT);
	TASK_CHECK(!memcmp(&map, &sentinel, sizeof(map)));

	// Temporary allocator failure.
	ufbx_extract_opts fail_tmp = { 0 };
	fail_tmp.temp_allocator.memory_limit = 1;
	map = sentinel;
	TASK_CHECK(ufbx_extract_scene(src, &char_a->typed_id, 1, &fail_tmp, &map, &error) == NULL);
	TASK_CHECK(!memcmp(&map, &sentinel, sizeof(map)));

	// After all failures the source scene must still be fully usable.
	uint32_t id = char_a->typed_id;
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, NULL, &error);
	TASK_CHECK(res != NULL);
	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

// -- Identity tests ----------------------------------------------------------

static int test_identity_source_lifetime(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);
	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	uint32_t id = char_a->typed_id;
	ufbx_extract_map map = { 0 };
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, &map, &error);
	TASK_CHECK(res != NULL);

	// Free the source before touching the result further.
	ufbx_free_scene(src);

	ufbx_evaluate_opts opts = { 0 };
	opts.evaluate_skinning = true;
	ufbx_scene *evaluated = ufbx_evaluate_scene(res, NULL, 0.25, &opts, &error);
	TASK_CHECK(evaluated != NULL);
	TASK_CHECK(evaluated->meshes.count == 1);
	for (size_t j = 0; j < evaluated->meshes.data[0]->num_indices; j++) {
		ufbx_vec3 p = ufbx_get_vertex_vec3(&evaluated->meshes.data[0]->skinned_position, j);
		TASK_CHECK(p.x == p.x && p.y == p.y && p.z == p.z);
	}
	ufbx_free_scene(evaluated);

	ufbx_baked_anim *bake = ufbx_bake_anim(res, NULL, NULL, &error);
	TASK_CHECK(bake != NULL);
	TASK_CHECK(bake->nodes.count >= 1);
	ufbx_free_baked_anim(bake);

	// Name lookup still works on the result.
	TASK_CHECK(ufbx_find_node(res, "HipA") != NULL);

	ufbx_free_scene(res);
	return 0;
}

static int test_identity_interleaved_results(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);
	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	uint32_t id = char_a->typed_id;

	ufbx_scene *res1 = ufbx_extract_scene(src, &id, 1, NULL, NULL, &error);
	ufbx_scene *res2 = ufbx_extract_scene(src, &id, 1, NULL, NULL, &error);
	TASK_CHECK(res1 && res2);
	TASK_CHECK(res1 != res2);

	ufbx_evaluate_opts opts = { 0 };
	opts.evaluate_skinning = true;

	ufbx_scene *eval1 = ufbx_evaluate_scene(res1, NULL, 0.1, &opts, &error);
	ufbx_scene *eval2 = ufbx_evaluate_scene(res2, NULL, 0.2, &opts, &error);
	TASK_CHECK(eval1 && eval2);

	// Free the first result while the second stays alive and interleave more evaluation.
	ufbx_free_scene(res1);
	ufbx_scene *eval2b = ufbx_evaluate_scene(res2, NULL, 0.3, &opts, &error);
	TASK_CHECK(eval2b != NULL);
	ufbx_free_scene(eval2b);
	ufbx_free_scene(eval2);
	ufbx_free_scene(eval1);

	// The source must be unaffected.
	TASK_CHECK(src->elements.count > 0);
	TASK_CHECK(ufbx_find_node(src, "CharA") != NULL);
	ufbx_free_scene(res2);
	ufbx_free_scene(src);
	return 0;
}

static int test_identity_reextract(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);
	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	uint32_t id = char_a->typed_id;
	ufbx_scene *first = ufbx_extract_scene(src, &id, 1, NULL, NULL, &error);
	TASK_CHECK(first != NULL);

	// Re-extract from the result using its own typed IDs.
	ufbx_node *first_char_a = ufbx_find_node(first, "CharA");
	TASK_CHECK(first_char_a != NULL);
	uint32_t inner_id = first_char_a->typed_id;
	ufbx_extract_map inner_map = { 0 };
	ufbx_scene *second = ufbx_extract_scene(first, &inner_id, 1, NULL, &inner_map, &error);
	TASK_CHECK(second != NULL);
	TASK_CHECK(second->elements.count == first->elements.count);
	TASK_CHECK(second->nodes.count == first->nodes.count);
	TASK_CHECK(ufbx_find_node(second, "BodyA") != NULL);
	TASK_CHECK(ufbx_find_node(second, "CharB") == NULL);

	// Free the intermediate result before evaluating the second.
	ufbx_free_scene(first);
	ufbx_evaluate_opts opts = { 0 };
	opts.evaluate_skinning = true;
	ufbx_scene *evaluated = ufbx_evaluate_scene(second, NULL, 0.15, &opts, &error);
	TASK_CHECK(evaluated != NULL);
	ufbx_free_scene(evaluated);
	ufbx_free_scene(second);
	ufbx_free_scene(src);
	return 0;
}

// -- Animation tests ---------------------------------------------------------

static int test_animation_matches_source(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);
	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	uint32_t id = char_a->typed_id;
	ufbx_extract_map map = { 0 };
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, &map, &error);
	TASK_CHECK(res != NULL);

	// The result's own animation entry points are consistent.
	TASK_CHECK(res->anim != NULL);
	TASK_CHECK(res->anim->layers.count == 1);
	TASK_CHECK(res->anim_stacks.data[0]->anim == res->anim);
	TASK_CHECK(res->anim_layers.data[0]->anim->layers.count == 1);
	TASK_CHECK(res->anim_layers.data[0]->anim->layers.data[0] == res->anim_layers.data[0]);

	// Evaluate the same odd, out-of-order times on both scenes.
	static const double times[] = { 0.31, 0.0, 0.73, 0.13, 0.52, 0.27 };
	ufbx_evaluate_opts opts = { 0 };
	opts.evaluate_skinning = true;

	for (size_t i = 0; i < sizeof(times) / sizeof(times[0]); i++) {
		double time = times[i];
		ufbx_scene *src_eval = ufbx_evaluate_scene(src, NULL, time, &opts, &error);
		ufbx_scene *res_eval = ufbx_evaluate_scene(res, NULL, time, &opts, &error);
		TASK_CHECK(src_eval != NULL);
		TASK_CHECK(res_eval != NULL);

		// Hierarchy matrices match via the map.
		for (size_t n = 0; n < res->nodes.count; n++) {
			ufbx_node *res_node = res->nodes.data[n];
			ufbx_node *src_node = NULL;
			for (size_t s = 0; s < src->nodes.count; s++) {
				if (map.node_ids.data[src->nodes.data[s]->typed_id] == res_node->typed_id) { src_node = src->nodes.data[s]; break; }
			}
			TASK_CHECK(src_node != NULL);
			ufbx_node *src_eval_node = src_eval->nodes.data[src_node->typed_id];
			ufbx_node *res_eval_node = res_eval->nodes.data[res_node->typed_id];
			TASK_CHECK(matrix_equals(&src_eval_node->node_to_world, &res_eval_node->node_to_world, 1e-9));
			TASK_CHECK(matrix_equals(&src_eval_node->geometry_to_world, &res_eval_node->geometry_to_world, 1e-9));
		}

		// Morphed + skinned positions match via the map.
		TASK_CHECK(res_eval->meshes.count == 1);
		ufbx_mesh *res_mesh = res_eval->meshes.data[0];
		uint32_t src_mesh_id = UINT32_MAX;
		for (size_t s = 0; s < src->meshes.count; s++) {
			if (map.element_ids.data[src->meshes.data[s]->element.element_id] == res_mesh->element.element_id) {
				src_mesh_id = src->meshes.data[s]->typed_id;
			}
		}
		TASK_CHECK(src_mesh_id != UINT32_MAX);
		ufbx_mesh *src_mesh = src_eval->meshes.data[src_mesh_id];
		TASK_CHECK(src_mesh->num_indices == res_mesh->num_indices);
		TASK_CHECK(src_mesh->skinned_position.exists);
		TASK_CHECK(res_mesh->skinned_position.exists);
		for (size_t j = 0; j < res_mesh->num_indices; j++) {
			ufbx_vec3 a = ufbx_get_vertex_vec3(&src_mesh->skinned_position, j);
			ufbx_vec3 b = ufbx_get_vertex_vec3(&res_mesh->skinned_position, j);
			TASK_CHECK(nearly_equal_real(a.x, b.x, 1e-7));
			TASK_CHECK(nearly_equal_real(a.y, b.y, 1e-7));
			TASK_CHECK(nearly_equal_real(a.z, b.z, 1e-7));
		}

		ufbx_free_scene(src_eval);
		ufbx_free_scene(res_eval);
	}

	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

static int test_animation_manual_transform_check(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);
	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	uint32_t id = char_a->typed_id;
	ufbx_extract_map map = { 0 };
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, &map, &error);
	TASK_CHECK(res != NULL);

	// Manually compose the non-commutative chain:
	//   root * charA * hipA * spineA * bodyA
	// using evaluated local transforms from the result scene, and compare it
	// against the result node's evaluated world matrix.
	static const double times[] = { 0.0, 0.2, 0.4, 0.6 };
	for (size_t i = 0; i < sizeof(times) / sizeof(times[0]); i++) {
		double time = times[i];
		ufbx_anim *anim = res->anim;
		ufbx_node *root = ufbx_find_node(res, "");
		ufbx_node *char_node = ufbx_find_node(res, "CharA");
		ufbx_node *hip = ufbx_find_node(res, "HipA");
		ufbx_node *spine = ufbx_find_node(res, "SpineA");
		ufbx_node *body = ufbx_find_node(res, "BodyA");
		TASK_CHECK(root && char_node && hip && spine && body);

		ufbx_transform t_root = ufbx_evaluate_transform(anim, root, time);
		ufbx_transform t_char = ufbx_evaluate_transform(anim, char_node, time);
		ufbx_transform t_hip = ufbx_evaluate_transform(anim, hip, time);
		ufbx_transform t_spine = ufbx_evaluate_transform(anim, spine, time);
		ufbx_transform t_body = ufbx_evaluate_transform(anim, body, time);
		ufbx_matrix m_root = ufbx_transform_to_matrix(&t_root);
		ufbx_matrix m_char = ufbx_transform_to_matrix(&t_char);
		ufbx_matrix m_hip = ufbx_transform_to_matrix(&t_hip);
		ufbx_matrix m_spine = ufbx_transform_to_matrix(&t_spine);
		ufbx_matrix m_body = ufbx_transform_to_matrix(&t_body);
		ufbx_matrix manual = m_root;
		manual = ufbx_matrix_mul(&manual, &m_char);
		manual = ufbx_matrix_mul(&manual, &m_hip);
		manual = ufbx_matrix_mul(&manual, &m_spine);
		manual = ufbx_matrix_mul(&manual, &m_body);

		ufbx_scene *eval = ufbx_evaluate_scene(res, NULL, time, NULL, &error);
		TASK_CHECK(eval != NULL);
		ufbx_node *eval_body = eval->nodes.data[body->typed_id];
		TASK_CHECK(matrix_equals(&manual, &eval_body->node_to_world, 1e-9));
		ufbx_free_scene(eval);
	}

	// The source must evaluate to the same transform chain.
	ufbx_node *src_body = ufbx_find_node(src, "BodyA");
	ufbx_node *res_body = ufbx_find_node(res, "BodyA");
	for (size_t i = 0; i < sizeof(times) / sizeof(times[0]); i++) {
		double time = times[i];
		ufbx_transform a = ufbx_evaluate_transform(src->anim, src_body, time);
		ufbx_transform b = ufbx_evaluate_transform(res->anim, res_body, time);
		ufbx_matrix ma = ufbx_transform_to_matrix(&a);
		ufbx_matrix mb = ufbx_transform_to_matrix(&b);
		TASK_CHECK(matrix_equals(&ma, &mb, 1e-9));
	}

	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

static int test_animation_layer_weights_and_morphs(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);
	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	uint32_t id = char_a->typed_id;
	ufbx_extract_map map = { 0 };
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, &map, &error);
	TASK_CHECK(res != NULL);

	// Source layer weight preserved.
	ufbx_anim_layer *src_layer = src->anim_layers.data[0];
	ufbx_anim_layer *res_layer = res->anim_layers.data[0];
	TASK_CHECK(nearly_equal_real(src_layer->weight, res_layer->weight, 1e-9));
	TASK_CHECK(src_layer->weight_is_animated == res_layer->weight_is_animated);
	TASK_CHECK(src_layer->blended == res_layer->blended);
	TASK_CHECK(src_layer->additive == res_layer->additive);
	TASK_CHECK(src_layer->compose_rotation == res_layer->compose_rotation);
	TASK_CHECK(src_layer->compose_scale == res_layer->compose_scale);

	// Sparse intermediate morph channel is retained with its keyframe/target weight.
	ufbx_blend_channel *mid = NULL, *full = NULL;
	for (size_t i = 0; i < res->blend_channels.count; i++) {
		if (!strcmp(res->blend_channels.data[i]->name.data, "MorphMid")) mid = res->blend_channels.data[i];
		if (!strcmp(res->blend_channels.data[i]->name.data, "MorphFull")) full = res->blend_channels.data[i];
	}
	TASK_CHECK(mid != NULL);
	TASK_CHECK(full != NULL);
	TASK_CHECK(mid->keyframes.count == 1);
	TASK_CHECK(nearly_equal_real(mid->keyframes.data[0].target_weight, 0.5, 1e-9));
	TASK_CHECK(mid->target_shape != NULL);
	TASK_CHECK(mid->target_shape->element.scene == res);

	// The deform percent animation targets the retained channel.
	ufbx_anim_prop *prop = ufbx_find_anim_prop(res_layer, &mid->element, "DeformPercent");
	TASK_CHECK(prop != NULL);
	ufbx_real w0 = ufbx_evaluate_anim_value_real(prop->anim_value, 0.0);
	ufbx_real w1 = ufbx_evaluate_anim_value_real(prop->anim_value, 1.0);
	TASK_CHECK(!nearly_equal_real(w0, w1, 1e-6));

	// Evaluated morph positions must differ from the static mesh at full weight.
	ufbx_evaluate_opts opts = { 0 };
	opts.evaluate_skinning = true;
	ufbx_scene *eval = ufbx_evaluate_scene(res, NULL, 1.0, &opts, &error);
	TASK_CHECK(eval != NULL);
	ufbx_mesh *mesh = eval->meshes.data[0];
	TASK_CHECK(mesh->skinned_position.exists);
	int differs = 0;
	for (size_t j = 0; j < mesh->num_indices; j++) {
		ufbx_vec3 p = ufbx_get_vertex_vec3(&mesh->skinned_position, j);
		ufbx_vec3 s = ufbx_get_vertex_vec3(&mesh->vertex_position, j);
		if (!nearly_equal_real(p.x, s.x, 1e-7) || !nearly_equal_real(p.y, s.y, 1e-7) || !nearly_equal_real(p.z, s.z, 1e-7)) differs = 1;
	}
	TASK_CHECK(differs);

	ufbx_free_scene(eval);
	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

static int test_animation_skin_vertex_matrices(void)
{
	ufbx_error error;
	ufbx_scene *src = load_fixture(&error);
	TASK_CHECK(src != NULL);
	ufbx_node *char_a = ufbx_find_node(src, "CharA");
	uint32_t id = char_a->typed_id;
	ufbx_extract_map map = { 0 };
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, &map, &error);
	TASK_CHECK(res != NULL);

	ufbx_evaluate_opts opts = { 0 };
	opts.evaluate_skinning = true;
	static const double times[] = { 0.05, 0.35, 0.65 };
	for (size_t i = 0; i < sizeof(times) / sizeof(times[0]); i++) {
		double time = times[i];
		ufbx_scene *src_eval = ufbx_evaluate_scene(src, NULL, time, &opts, &error);
		ufbx_scene *res_eval = ufbx_evaluate_scene(res, NULL, time, &opts, &error);
		TASK_CHECK(src_eval && res_eval);

		ufbx_mesh *res_mesh = res_eval->meshes.data[0];
		uint32_t src_mesh_id = UINT32_MAX;
		for (size_t s = 0; s < src->meshes.count; s++) {
			if (map.element_ids.data[src->meshes.data[s]->element.element_id] == res_mesh->element.element_id) src_mesh_id = src->meshes.data[s]->typed_id;
		}
		TASK_CHECK(src_mesh_id != UINT32_MAX);
		ufbx_mesh *src_mesh = src_eval->meshes.data[src_mesh_id];
		TASK_CHECK(src_mesh->skin_deformers.count == 1);
		TASK_CHECK(res_mesh->skin_deformers.count == 1);
		// The result skin is a distinct object from the source skin.
		TASK_CHECK(src_mesh->skin_deformers.data[0] != res_mesh->skin_deformers.data[0]);

		ufbx_skin_deformer *src_skin = src_mesh->skin_deformers.data[0];
		ufbx_skin_deformer *res_skin = res_mesh->skin_deformers.data[0];
		TASK_CHECK(src_skin->vertices.count == res_skin->vertices.count);
		ufbx_matrix fallback = ufbx_identity_matrix;
		for (size_t v = 0; v < res_skin->vertices.count; v++) {
			ufbx_matrix a = ufbx_get_skin_vertex_matrix(src_skin, v, &fallback);
			ufbx_matrix b = ufbx_get_skin_vertex_matrix(res_skin, v, &fallback);
			TASK_CHECK(matrix_equals(&a, &b, 1e-7));
		}

		ufbx_free_scene(src_eval);
		ufbx_free_scene(res_eval);
	}

	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

// A second fixture with one textured and one untextured character, used to
// verify that unsupported content only fails when it enters the closure.
static const char textured_fbx[] =
	"; FBX 7.4.0 project file\n"
	"FBXHeaderExtension: { FBXHeaderVersion: 1003\n"
	" FBXVersion: 7400\n"
	"}\n"
	"Objects: {\n"
	" Model: 10, \"Model::TexMesh\", \"Mesh\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 0, 0\n"
	" } }\n"
	" Model: 20, \"Model::PlainMesh\", \"Mesh\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 5, 0, 0\n"
	" } }\n"
	" Geometry: 11, \"Geometry::TexGeo\", \"Mesh\" {\n"
	"  Vertices: *9 { a: 0,0,0,1,0,0,0,1,0 }\n"
	"  PolygonVertexIndex: *3 { a: 0,1,-3 }\n"
	" }\n"
	" Geometry: 21, \"Geometry::PlainGeo\", \"Mesh\" {\n"
	"  Vertices: *9 { a: 0,0,0,1,0,0,0,1,0 }\n"
	"  PolygonVertexIndex: *3 { a: 0,1,-3 }\n"
	" }\n"
	" Material: 30, \"Material::Textured\", \"\" { ShadingModel: \"lambert\"\n"
	"  Properties70: { P: \"DiffuseColor\", \"Color\", \"\", \"A\", 0.5, 0.5, 0.5\n"
	"  }\n"
	" }\n"
	" Texture: 31, \"Texture::DiffuseTex\", \"\" {\n"
	"  FileName: \"diffuse.png\"\n"
	" }\n"
	"}\n"
	"Connections: {\n"
	" C: \"OO\", 10, 0\n"
	" C: \"OO\", 20, 0\n"
	" C: \"OO\", 11, 10\n"
	" C: \"OO\", 21, 20\n"
	" C: \"OO\", 30, 10\n"
	" C: \"OO\", 31, 30, \"DiffuseColor\"\n"
	"}\n";

static ufbx_scene *load_textured_fixture(ufbx_error *error)
{
	return ufbx_load_memory(textured_fbx, sizeof(textured_fbx) - 1, NULL, error);
}

static int test_closure_unsupported_scope(void)
{
	ufbx_error error;
	ufbx_scene *src = load_textured_fixture(&error);
	TASK_CHECK(src != NULL);
	TASK_CHECK(src->textures.count == 1);

	ufbx_node *tex = ufbx_find_node(src, "TexMesh");
	ufbx_node *plain = ufbx_find_node(src, "PlainMesh");
	TASK_CHECK(tex && plain);

	// Selecting the textured character must fail: the material is in the closure.
	ufbx_extract_map map = { 0 };
	ufbx_scene *res_tex = ufbx_extract_scene(src, &tex->typed_id, 1, NULL, &map, &error);
	TASK_CHECK(res_tex == NULL);
	TASK_CHECK(error.description.length > 0);

	// Selecting the untextured character must succeed despite the texture
	// existing elsewhere in the file.
	ufbx_extract_map map_plain = { 0 };
	ufbx_scene *res_plain = ufbx_extract_scene(src, &plain->typed_id, 1, NULL, &map_plain, &error);
	TASK_CHECK(res_plain != NULL);
	TASK_CHECK(res_plain->textures.count == 0);
	TASK_CHECK(res_plain->materials.count == 0);
	TASK_CHECK(ufbx_find_node(res_plain, "TexMesh") == NULL);
	// The textured material is not in the result, and its map is UINT32_MAX.
	for (size_t i = 0; i < src->materials.count; i++) {
		TASK_CHECK(map_plain.element_ids.data[src->materials.data[i]->element.element_id] == UINT32_MAX);
	}
	for (size_t i = 0; i < src->textures.count; i++) {
		TASK_CHECK(map_plain.element_ids.data[src->textures.data[i]->element.element_id] == UINT32_MAX);
	}

	ufbx_free_scene(res_plain);
	ufbx_free_scene(src);
	return 0;
}

// A third fixture where a skinned mesh's cluster references a bone in another
// subtree, with an unrelated sibling bone that must not be pulled in.
static const char cross_bone_fbx[] =
	"; FBX 7.4.0 project file\n"
	"FBXHeaderExtension: { FBXHeaderVersion: 1003\n"
	" FBXVersion: 7400\n"
	"}\n"
	"Objects: {\n"
	" NodeAttribute: 900, \"NodeAttribute::RigRoot\", \"LimbNode\" { TypeFlags: \"Skeleton\"\n"
	"  Properties70: { P: \"Size\", \"double\", \"Number\", \"\", 2\n"
	"  }\n"
	" }\n"
	" NodeAttribute: 901, \"NodeAttribute::RigHand\", \"LimbNode\" { TypeFlags: \"Skeleton\"\n"
	"  Properties70: { P: \"Size\", \"double\", \"Number\", \"\", 2\n"
	"  }\n"
	" }\n"
	" NodeAttribute: 902, \"NodeAttribute::RigSibling\", \"LimbNode\" { TypeFlags: \"Skeleton\"\n"
	"  Properties70: { P: \"Size\", \"double\", \"Number\", \"\", 2\n"
	"  }\n"
	" }\n"
	" Model: 100, \"Model::Hero\", \"Null\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 0, 0\n"
	" } }\n"
	" Model: 101, \"Model::Root\", \"Null\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 0, 0\n"
	" } }\n"
	" Model: 102, \"Model::RigRoot\", \"LimbNode\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 1, 0\n"
	" } }\n"
	" Model: 103, \"Model::RigHand\", \"LimbNode\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 1, 0, 0\n"
	" } }\n"
	" Model: 104, \"Model::RigSibling\", \"LimbNode\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 0, 1\n"
	" } }\n"
	" Model: 110, \"Model::Body\", \"Mesh\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 0, 0\n"
	" } }\n"
	" Geometry: 111, \"Geometry::BodyGeo\", \"Mesh\" {\n"
	"  Vertices: *6 { a: 0,0,0,1,0,0 }\n"
	"  PolygonVertexIndex: *2 { a: 0,1,-2 }\n"
	" }\n"
	" Deformer: 120, \"Deformer::Skin\", \"Skin\" { SkinningType: \"Linear\"\n"
	" }\n"
	" Deformer: 121, \"SubDeformer::HandCluster\", \"Cluster\" {\n"
	"  Indexes: *2 { a: 0,1 }\n"
	"  Weights: *2 { a: 1,1 }\n"
	"  Transform: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
	"  TransformLink: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
	" }\n"
	"}\n"
	"Connections: {\n"
	" C: \"OO\", 100, 0\n"
	" C: \"OO\", 101, 100\n"
	" C: \"OO\", 102, 100\n"
	" C: \"OO\", 103, 102\n"
	" C: \"OO\", 104, 102\n"
	" C: \"OO\", 110, 101\n"
	" C: \"OO\", 111, 110\n"
	" C: \"OO\", 120, 111\n"
	" C: \"OO\", 121, 120\n"
	" C: \"OO\", 103, 121\n"
	" C: \"OO\", 900, 102\n"
	" C: \"OO\", 901, 103\n"
	" C: \"OO\", 902, 104\n"
	"}\n";

static int test_closure_cross_bone_dependency(void)
{
	ufbx_error error;
	ufbx_scene *src = ufbx_load_memory(cross_bone_fbx, sizeof(cross_bone_fbx) - 1, NULL, &error);
	TASK_CHECK(src != NULL);
	ufbx_node *body = ufbx_find_node(src, "Body");
	TASK_CHECK(body != NULL);

	uint32_t id = body->typed_id;
	ufbx_extract_map map = { 0 };
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, &map, &error);
	TASK_CHECK(res != NULL);

	// Dependency bone and its ancestors are retained.
	TASK_CHECK(ufbx_find_node(res, "Body") != NULL);
	TASK_CHECK(ufbx_find_node(res, "RigHand") != NULL);
	ufbx_node *rig_hand = ufbx_find_node(res, "RigHand");
	TASK_CHECK(rig_hand->bone != NULL);
	TASK_CHECK(rig_hand->bone->element.scene == res);

	// The dependency bone does not expand its own descendants/siblings.
	TASK_CHECK(ufbx_find_node(res, "RigSibling") == NULL);

	// Dependency nodes keep their own attributes/properties.
	ufbx_node *rig_root = ufbx_find_node(res, "RigRoot");
	TASK_CHECK(rig_root != NULL);
	TASK_CHECK(rig_root->props.props.count > 0);

	// Cluster points at the retained bone node.
	TASK_CHECK(res->skin_clusters.count == 1);
	TASK_CHECK(res->skin_clusters.data[0]->bone_node == rig_hand);

	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

static int test_animation_shared_curve_multi_layer(void)
{
	static const char fbx[] =
		"; FBX 7.4.0 project file\n"
		"FBXHeaderExtension: { FBXHeaderVersion: 1003\n"
		" FBXVersion: 7400\n"
		"}\n"
		"Objects: {\n"
		" Model: 100, \"Model::Pivot\", \"Null\" { Properties70: { P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\", 0, 0, 0\n"
		" } }\n"
		" AnimationStack: 700, \"AnimStack::Take\", \"\" {\n"
		"  Properties70: { P: \"LocalStart\", \"KTime\", \"Time\", \"\", 0\n"
		"   P: \"LocalStop\", \"KTime\", \"Time\", \"\", 15395386000\n"
		"  }\n"
		" }\n"
		" AnimationLayer: 701, \"AnimLayer::Layer1\", \"\" {\n"
		" }\n"
		" AnimationLayer: 702, \"AnimLayer::Layer2\", \"\" {\n"
		" }\n"
		" AnimationCurveNode: 710, \"AnimCurveNode::T1\", \"\" {\n"
		"  Properties70: { P: \"d|X\", \"Number\", \"\", \"A\", 0\n"
		"  }\n"
		" }\n"
		" AnimationCurveNode: 711, \"AnimCurveNode::T2\", \"\" {\n"
		"  Properties70: { P: \"d|X\", \"Number\", \"\", \"A\", 0\n"
		"  }\n"
		" }\n"
		" AnimationCurve: 720, \"AnimCurve::Shared\", \"\" {\n"
		"  Default: 0\n"
		"  KeyVer: 4009\n"
		"  KeyTime: *2 { a: 0,15395386000 }\n"
		"  KeyValueFloat: *2 { a: 0,4 }\n"
		"  KeyAttrFlags: *2 { a: 1032,1032 }\n"
		"  KeyAttrDataFloat: *8 { a: 0,0,218434821,0, 0,0,218434821,0 }\n"
		"  KeyAttrRefCount: *2 { a: 1,1 }\n"
		" }\n"
		"}\n"
		"Connections: {\n"
		" C: \"OO\", 100, 0\n"
		" C: \"OO\", 701, 700\n"
		" C: \"OO\", 702, 700\n"
		" C: \"OO\", 710, 701\n"
		" C: \"OO\", 711, 702\n"
		" C: \"OP\", 720, 710, \"d|X\"\n"
		" C: \"OP\", 720, 711, \"d|X\"\n"
		" C: \"OP\", 710, 100, \"Lcl Translation\"\n"
		" C: \"OP\", 711, 100, \"Lcl Translation\"\n"
		"}\n";

	ufbx_error error;
	ufbx_scene *src = ufbx_load_memory(fbx, sizeof(fbx) - 1, NULL, &error);
	TASK_CHECK(src != NULL);
	TASK_CHECK(src->anim_layers.count == 2);
	TASK_CHECK(src->anim_values.count == 2);
	TASK_CHECK(src->anim_curves.count == 1);

	uint32_t id = ufbx_find_node(src, "Pivot")->typed_id;
	ufbx_scene *res = ufbx_extract_scene(src, &id, 1, NULL, NULL, &error);
	TASK_CHECK(res != NULL);

	// Both layers and both values are retained, but the shared curve is kept once.
	TASK_CHECK(res->anim_stacks.count == 1);
	TASK_CHECK(res->anim_layers.count == 2);
	TASK_CHECK(res->anim_values.count == 2);
	TASK_CHECK(res->anim_curves.count == 1);
	TASK_CHECK(res->anim_values.data[0]->curves[0] == res->anim_values.data[1]->curves[0]);
	TASK_CHECK(res->anim_values.data[0]->curves[0] == res->anim_curves.data[0]);
	TASK_CHECK(res->anim_curves.data[0]->element.scene == res);
	TASK_CHECK(res->anim_curves.data[0]->keyframes.count == 2);

	ufbx_free_scene(res);
	ufbx_free_scene(src);
	return 0;
}

// -- Registration ------------------------------------------------------------

const struct task_case task_cases[] = {
	{ "closure",  "two_characters",          test_closure_two_characters },
	{ "closure",  "shared_mesh_instance",    test_closure_shared_mesh_instance },
	{ "closure",  "ownership_dense_ids",     test_closure_ownership_and_dense_ids },
	{ "closure",  "ordering_and_names",      test_closure_ordering_and_names },
	{ "closure",  "repeat_and_overlap",      test_closure_repeat_and_overlap },
	{ "closure",  "failures",                test_closure_failures },
	{ "closure",  "unsupported_scope",       test_closure_unsupported_scope },
	{ "closure",  "cross_bone_dependency",   test_closure_cross_bone_dependency },
	{ "identity", "source_lifetime",         test_identity_source_lifetime },
	{ "identity", "interleaved_results",     test_identity_interleaved_results },
	{ "identity", "reextract",               test_identity_reextract },
	{ "animation","matches_source",          test_animation_matches_source },
	{ "animation","manual_transform",        test_animation_manual_transform_check },
	{ "animation","layer_weights_and_morphs",test_animation_layer_weights_and_morphs },
	{ "animation","skin_vertex_matrices",    test_animation_skin_vertex_matrices },
	{ "animation","shared_curve_multi_layer",test_animation_shared_curve_multi_layer },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

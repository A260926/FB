# Skeletal Animation and Software Skinning
The aim of this project is to provide simple skeletal animation and software skinning (on the CPU) in C++.

This project can be used by developers who want to quickly add simple animations to their project. For commercial software this project may be... lacking... but can be used as a base to improve upon.

## Features
Feature       | Yes          | No     | Notes
------------- | :----------: | :----: | ----
Model Loading | V            |        | By using Assimp
Skeletal Animation | V       |        |
Vertex Animation |           | X      |
Rendering     |              | X      |
CPU Skinning  | V            |        |
GPU Skinning  |              | X      |
Skinned Vertices | V         |        |
Skinned Normals |            | X      | To do
Materials     |              | X      | To do
Textures      |              | X      | To do
Multi-threaded  |            | X      | Will maybe add
Highly Optimized    |        | X      | 

## Dependencies
The SkeletalAnimation project is only dependent on [GLM](http://glm.g-truc.net/).

The AssimpConverter project is dependent on [Assimp](http://assimp.sourceforge.net/index.html) and SkeletalAnimation.

In order to compile the projects, both project files need to be modified to use the include files, and link with their respective dependencies.

## Usage
Make sure your project links with `SkeletalAnimation.lib`, or compile `SkeletalModel.cpp` into your project.

### Loading
If you do not have your own model loader you can use Assimp to load a model and use AssimpConverter to convert it to a `SkeletalModel` that can be rendered and animated:

```
void LoadModel()
{
	Assimp::Importer Importer;
	const aiScene* pScene = Importer.ReadFile("some_animated_model.fbx",
		aiProcess_LimitBoneWeights |
		aiProcess_Triangulate |
		aiProcess_JoinIdenticalVertices |
		aiProcess_SortByPType);

	AssimpConverter::Convert(pScene, g_AnimatedModel);
}
```

### Animating
After the `SkeletalModel` has been loaded it needs to be updated every frame to make it animate:
```
void Update(float a_Dt) // a_Dt is the elapsed time since last frame in seconds
{
  g_AnimatedModel.Update(a_Dt);
}
```

### Rendering
Here is some (very crude) example code to demonstrate how to render the animated model using OpenGL:
```
void Render()
{
	for (unsigned int i = 0; i < g_AnimatedModel.GetNumMeshes(); ++i)
	{
		const SA::sAnimatedMesh& AnimMesh = g_AnimatedModel.GetMesh(i);

		glBegin(GL_TRIANGLES);
		for (unsigned int i = 0; i < AnimMesh.NumIndices; ++i)
		{
			unsigned int Index = AnimMesh.pIndices[i];
			glm::vec3 n = AnimMesh.pNormals[Index];
			glm::vec3 v = AnimMesh.pTransformedVertices[Index];
			
			glColor4f(n.x, n.y, n.z, 1);
			glVertex3f(v.x, v.y, v.z);
		}
		glEnd();
	}
}
```

# Skinning Adjoint (keyframe tuning)
`SkinningAdjoint.h` adds a differentiable path through the same sampling, parent
chain and weight interpretation used by `Update`. It lets you tune translation
and rotation keys against a surface error instead of only playing forward.

```cpp
SA::SkinningTape tape;
SA::RecordSkinning(model, {0.0, 0.25, 0.5}, tape);   // forward record

SA::SkinningGradient grad;
SA::BackpropSkinning(tape, {dL_dv0, dL_dv1, dL_dv2}, grad);
```

### Perturbation direction
`grad.channels[i].positionKeys[k]` is the derivative with respect to the
translation `xyz` of key `k` of `NodeAnimations[i]`, in the channel/key order of
the animation. `grad.channels[i].rotationKeys[k]` is the derivative with respect
to the **three-vector right perturbation** `delta` of
`q -> q * Exp(delta)`, where `Exp` maps a rotation vector to a unit quaternion.
It is *not* a four-component quaternion gradient. Because the forward uses the
shortest-arc SLERP (with its near-collinear linear branch), both endpoint keys
receive gradient; negating any source key leaves both the geometry and these
rotation gradients unchanged.

Only translation and rotation values are differentiated. Times, bone weights
and bind matrices are treated as constants.

### Record lifetime
The tape owns every value and index the reverse pass needs: vertices, weights,
parent links, offsets, global inverse, sampled key intervals and the SLERP
branch choice. It stays valid after the source `SkeletalModel` is destroyed,
after the animation is edited, and after another tape is recorded. One tape can
be back-propagated repeatedly with different cotangents; each call starts from
zero and only touches the output gradient.

### Cost
`BackpropSkinning` merges all vertices influenced by a bone (and its
descendants' cotangents) before walking the parent chain once per sample, then
adds contributions that land on the same key. It does not perturb parameters,
finite-difference, replay the skeleton per key, or build a vertex-to-parameter
Jacobian. `reverseBoneVisits` and `reverseInfluenceVisits` report the bone and
weight entries actually visited by the reverse loops.

# References

http://ogldev.atspace.co.uk/www/tutorial38/tutorial38.html


# three.js

[![NPM Package][npm]][npm-url]
[![Build Size][build-size]][build-size-url]
[![NPM Downloads][npm-downloads]][npmtrends-url]
[![jsDelivr Downloads][jsdelivr-downloads]][jsdelivr-url]
[![Discord][discord]][discord-url]

#### JavaScript 3D library

The aim of the project is to create an easy-to-use, lightweight, cross-browser, general-purpose 3D library. The current builds only include WebGL and WebGPU renderers but SVG and CSS3D renderers are also available as addons.

[Examples](https://threejs.org/examples/) &mdash;
[Docs](https://threejs.org/docs/) &mdash;
[Manual](https://threejs.org/manual/) &mdash;
[Wiki](https://github.com/mrdoob/three.js/wiki) &mdash;
[Migrating](https://github.com/mrdoob/three.js/wiki/Migration-Guide) &mdash;
[Questions](https://stackoverflow.com/questions/tagged/three.js) &mdash;
[Forum](https://discourse.threejs.org/) &mdash;
[Discord](https://discord.gg/56GBJwAnUS)

### Usage

This code creates a scene, a camera, and a geometric cube, and it adds the cube to the scene. It then creates a `WebGL` renderer for the scene and camera, and it adds that viewport to the `document.body` element. Finally, it animates the cube within the scene for the camera.

```javascript
import * as THREE from 'three';

const width = window.innerWidth, height = window.innerHeight;

// init

const camera = new THREE.PerspectiveCamera( 70, width / height, 0.01, 10 );
camera.position.z = 1;

const scene = new THREE.Scene();

const geometry = new THREE.BoxGeometry( 0.2, 0.2, 0.2 );
const material = new THREE.MeshNormalMaterial();

const mesh = new THREE.Mesh( geometry, material );
scene.add( mesh );

const renderer = new THREE.WebGLRenderer( { antialias: true } );
renderer.setSize( width, height );
renderer.setAnimationLoop( animate );
document.body.appendChild( renderer.domElement );

// animation

function animate( time ) {

	mesh.rotation.x = time / 2000;
	mesh.rotation.y = time / 1000;

	renderer.render( scene, camera );

}
```

If everything goes well, you should see [this](https://jsfiddle.net/w43x5Lgh/).

### Stable GPU depth sorting for transparent instances

The WebGPU addon `examples/jsm/gpgpu/DepthSortedInstances.js` sorts instance
indices by ascending view-space depth entirely on the GPU. It runs a stable
least-significant-digit radix sort over the full 32-bit depth key (eight
four-bit passes), so instances with equal depth — including positive and
negative zero — keep their original relative order and back-to-front blending
stays stable between frames.

```js
import { StorageBufferAttribute } from 'three/webgpu';
import { storage, instanceIndex } from 'three/tsl';
import { DepthSortedInstances } from 'three/addons/gpgpu/DepthSortedInstances.js';

// `positions` is a vec4 storage node whose first `capacity` entries are the
// local-space instance centers (w = 1). It is borrowed and never modified.
const sorted = new DepthSortedInstances( positions, capacity, { workgroupSize: 64 } );

sorted.sort( renderer, modelViewMatrix, liveCount );

// sorted.orderRead holds the original instance indices, back to front.
material.positionNode = instancePositions
	.element( sorted.orderRead.element( instanceIndex ) ).xyz;
material.colorNode = instanceColors
	.element( sorted.orderRead.element( instanceIndex ) );
```

Only the WebGPU backend is supported. Nothing is read back to the CPU, no CPU
sorting or depth quantization is performed, and `dispose()` releases only the
buffers and compute nodes owned by the sorter — the borrowed position node
keeps working and a repeated `dispose()` is safe. A runnable, headless example
lives in `examples/depth-sorted-instances.mjs`.

### Cloning this repository

Cloning the repo with all its history results in a ~2 GB download. If you don't need the whole history you can use the `depth` parameter to significantly reduce download size.

```sh
git clone --depth=1 https://github.com/mrdoob/three.js.git
```

### Change log

[Releases](https://github.com/mrdoob/three.js/releases)


[npm]: https://img.shields.io/npm/v/three
[npm-url]: https://www.npmjs.com/package/three
[build-size]: https://badgen.net/bundlephobia/minzip/three
[build-size-url]: https://bundlephobia.com/result?p=three
[npm-downloads]: https://img.shields.io/npm/dw/three
[npmtrends-url]: https://www.npmtrends.com/three
[jsdelivr-downloads]: https://data.jsdelivr.com/v1/package/npm/three/badge?style=rounded
[jsdelivr-url]: https://www.jsdelivr.com/package/npm/three
[discord]: https://img.shields.io/discord/685241246557667386
[discord-url]: https://discord.gg/56GBJwAnUS

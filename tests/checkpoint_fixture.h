// Programmatically generated short DragonBones data for the checkpoint suite.
// Every scene is plain JSON built here, so the tests exercise the real JSON
// parser and runtime rather than hand-built object graphs.
#ifndef ANIMATION_CHECKPOINT_FIXTURE_H
#define ANIMATION_CHECKPOINT_FIXTURE_H

#include "task_support/headless.h"

#include <string>

namespace fixture
{
using namespace dragonBones;

// A two-bone rig with an Image slot and a Mesh slot (with a sparse FFD
// timeline), zOrder and colour/display timelines, frame/sound events, bone
// masks and fade-friendly layers.
inline std::string layeredRig()
{
    return R"JSON({
 "version":"5.5","compatibleVersion":"5.5","name":"layered","frameRate":8,
 "armature":[{
  "name":"rig","type":"Armature",
  "bone":[
   {"name":"root"},
   {"name":"arm","parent":"root","transform":{"x":2,"y":1}},
   {"name":"hand","parent":"arm","transform":{"x":2,"y":0}}
  ],
  "slot":[
   {"name":"body","parent":"root","z":0},
   {"name":"hand","parent":"arm","z":1,"displayIndex":0},
   {"name":"fx","parent":"hand","z":2}
  ],
  "skin":[{"name":"default","slot":[
   {"name":"body","display":[
     {"name":"body_a","type":"image","path":"body_a"},
     {"name":"body_b","type":"image","path":"body_b"}
   ]},
   {"name":"hand","display":[
     {"name":"hand_a","type":"image","path":"hand_a"}
   ]},
   {"name":"fx","display":[
     {"name":"fx_mesh","type":"mesh","path":"fx_mesh",
      "vertices":[0,0, 1,0, 0,1, 1,1],
      "uvs":[0,0, 1,0, 0,1, 1,1],
      "triangles":[0,1,2, 1,3,2]}
   ]}
  ]}],
  "animation":[
   {"name":"walk","duration":8,"playTimes":0,
    "bone":[
     {"name":"arm","rotateFrame":[
       {"duration":4,"rotate":0,"tweenEasing":0},
       {"duration":4,"rotate":60,"tweenEasing":0}
     ]},
     {"name":"hand","translateFrame":[
       {"duration":4,"x":0,"y":0,"tweenEasing":0},
       {"duration":4,"x":1,"y":1,"tweenEasing":0}
     ]}
    ],
    "slot":[
     {"name":"body","displayFrame":[
       {"duration":4,"value":0},
       {"duration":4,"value":1}
     ]},
     {"name":"hand","colorFrame":[
       {"duration":4,"tweenEasing":0,"value":{"aM":100,"rM":100,"gM":100,"bM":100,"aO":0,"rO":0,"gO":0,"bO":0}},
       {"duration":4,"tweenEasing":0,"value":{"aM":40,"rM":100,"gM":100,"bM":100,"aO":0,"rO":0,"gO":0,"bO":0}}
     ]}
    ],
    "ffd":[
     {"name":"fx_mesh","slot":"fx","frame":[
       {"duration":4,"tweenEasing":0,"vertices":[0,0, 1,0, 0,1, 1,1]},
       {"duration":4,"tweenEasing":0,"offset":2,"vertices":[0.5, 0.5]}
     ]}
    ],
    "frame":[
     {"duration":4,"event":"mid","sound":"mid_sound"},
     {"duration":4,"event":"end"}
    ]
   },
   {"name":"wave","duration":6,"playTimes":0,
    "bone":[
     {"name":"arm","rotateFrame":[
       {"duration":3,"rotate":0,"tweenEasing":0},
       {"duration":3,"rotate":45,"tweenEasing":0}
     ]}
    ]
   },
   {"name":"tap","duration":4,"playTimes":2,
    "bone":[
     {"name":"hand","translateFrame":[
       {"duration":2,"x":0,"y":0,"tweenEasing":0},
       {"duration":2,"x":0.5,"y":0,"tweenEasing":0}
     ]}
    ]
   },
   {"name":"still","duration":4,"playTimes":0,
    "bone":[
     {"name":"root","translateFrame":[
       {"duration":4,"x":0,"y":0,"tweenEasing":0}
     ]}
    ]
   }
  ]
 }]})JSON";
}

// A single-bone rig used for isolation / instance-reuse cases.
inline std::string simpleRig()
{
    return R"JSON({
 "version":"5.5","compatibleVersion":"5.5","name":"simple","frameRate":8,
 "armature":[{
  "name":"rig","type":"Armature",
  "bone":[{"name":"root"}],
  "animation":[
   {"name":"spin","duration":8,"playTimes":0,
    "bone":[{"name":"root","rotateFrame":[
      {"duration":4,"rotate":0,"tweenEasing":0},
      {"duration":4,"rotate":90,"tweenEasing":0}
    ]}]}
  ]
 }]})JSON";
}

} // namespace fixture

#endif // ANIMATION_CHECKPOINT_FIXTURE_H

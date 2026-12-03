/**
 * Extract-sub-process additional module for bpmn-js.
 *
 * Registers the `extractSubProcess` service together with a multi-selection
 * context pad entry. A closed process fragment is wrapped into a new expanded
 * `bpmn:SubProcess` through a single commandStack entry, so one undo restores
 * the original objects and references while redo reuses the exact same new
 * element ids.
 *
 * The module is self contained: it only uses services injected by the
 * modeler, because the browser distribution exposes a single `BpmnJS` global.
 */

var COMMAND = 'extractSubProcess.refactor';

var PAD = { left: 120, right: 120, top: 80, bottom: 80 };

var MEMBER_TYPES = [
  'bpmn:Task',
  'bpmn:ExclusiveGateway',
  'bpmn:ParallelGateway'
];


// helpers ///////////////////////////////////////////////////////////////////

function is(element, type) {
  var bo = element && element.businessObject;

  return bo && typeof bo.$instanceOf === 'function' && bo.$instanceOf(type);
}

function isAny(element, types) {
  return types.some(function(type) {
    return is(element, type);
  });
}

function reject(reason, message, elements) {
  var ids = (elements || [])
    .filter(Boolean)
    .map(function(element) {
      return element.id;
    })
    .filter(Boolean);

  var error = new Error('抽取子流程被拒绝: ' + message + ' (' + ids.join(', ') + ')');

  error.reason = reason;
  error.elementIds = ids;

  throw error;
}

function pointsBBox(points) {
  var minX, minY, maxX, maxY;

  points.forEach(function(point) {
    var x = point.original ? point.original.x : point.x;
    var y = point.original ? point.original.y : point.y;

    if (minX === undefined || x < minX) {
      minX = x;
    }
    if (minY === undefined || y < minY) {
      minY = y;
    }
    if (maxX === undefined || x > maxX) {
      maxX = x;
    }
    if (maxY === undefined || y > maxY) {
      maxY = y;
    }
  });

  return { x: minX, y: minY, width: maxX - minX, height: maxY - minY };
}

function shapeBBox(shape) {
  return { x: shape.x, y: shape.y, width: shape.width, height: shape.height };
}

function unionBBox(a, b) {
  if (!a) {
    return b;
  }

  var x = Math.min(a.x, b.x);
  var y = Math.min(a.y, b.y);
  var right = Math.max(a.x + a.width, b.x + b.width);
  var bottom = Math.max(a.y + a.height, b.y + b.height);

  return { x: x, y: y, width: right - x, height: bottom - y };
}

function mid(shape) {
  return { x: shape.x + shape.width / 2, y: shape.y + shape.height / 2 };
}

function clonePoints(points) {
  return points.map(function(point) {
    var copy = { x: point.x, y: point.y };

    if (point.original) {
      copy.original = { x: point.original.x, y: point.original.y };
    }

    return copy;
  });
}

function cloneWaypoints(connection) {
  return clonePoints(connection.waypoints);
}


// planning / validation /////////////////////////////////////////////////////

function createPlan(elements) {
  if (!elements || !elements.length) {
    reject('EMPTY_SELECTION', '选择为空, 至少需要两个节点', []);
  }

  // duplicates
  var seen = {};

  elements.forEach(function(element) {
    if (seen[element.id]) {
      reject('DUPLICATE_ELEMENT', '选择中存在重复节点', [ element ]);
    }

    seen[element.id] = true;
  });

  // only shapes, no connections or labels
  elements.forEach(function(element) {
    if (element.waypoints) {
      reject('UNSUPPORTED_SELECTION', '不能选择连线, 只能选择节点', [ element ]);
    }

    if (element.type === 'label' || element.labelTarget) {
      reject('UNSUPPORTED_SELECTION', '不能选择标签', [ element ]);
    }
  });

  // boundary events may only join the fragment together with their host
  var explicitBoundary = elements.filter(function(element) {
    return is(element, 'bpmn:BoundaryEvent');
  });

  if (explicitBoundary.length) {
    reject('BOUNDARY_EVENT_SELECTED', '边界事件不能单独抽走, 选择其宿主任务即可', explicitBoundary);
  }

  // supported member types
  elements.forEach(function(element) {
    if (!isAny(element, MEMBER_TYPES)) {
      if (is(element, 'bpmn:SubProcess')) {
        reject('NESTED_SUB_PROCESS', '暂不支持抽取嵌套子流程', [ element ]);
      }

      if (is(element, 'bpmn:CallActivity')) {
        reject('CALL_ACTIVITY', '暂不支持抽取 CallActivity', [ element ]);
      }

      reject('UNSUPPORTED_ELEMENT_TYPE', '仅支持 Task、ExclusiveGateway 和 ParallelGateway', [ element ]);
    }
  });

  if (elements.length < 2) {
    reject('NOT_ENOUGH_ELEMENTS', '至少选择两个不同节点', elements);
  }

  // common direct container: a Process or a plain expanded SubProcess
  var container = elements[0].parent;

  if (!container) {
    reject('INVALID_CONTAINER', '节点缺少容器', elements);
  }

  var sameContainer = elements.every(function(element) {
    return element.parent === container;
  });

  if (!sameContainer) {
    reject('CROSS_CONTAINER', '所选节点跨越不同容器, 必须直属同一 Process 或展开 SubProcess', elements);
  }

  if (is(container, 'bpmn:Lane') || is(container, 'bpmn:Participant')) {
    reject('LANE_MEMBER', '泳道 / 池中的节点暂不支持抽取', elements);
  }

  if (!is(container, 'bpmn:Process') &&
      !(is(container, 'bpmn:SubProcess') && !container.businessObject.triggeredByEvent)) {
    reject('INVALID_CONTAINER', '容器必须是普通 Process 或普通展开 SubProcess', elements.concat(container));
  }

  if (is(container, 'bpmn:SubProcess') && container.collapsed) {
    reject('INVALID_CONTAINER', '容器必须是展开的 SubProcess', elements.concat(container));
  }

  // auto include boundary events attached to selected activities
  var memberList = elements.slice();
  var memberIds = {};

  memberList.forEach(function(member) {
    memberIds[member.id] = true;
  });

  var boundaryEvents = [];

  elements.forEach(function(member) {
    (member.attachers || []).forEach(function(attacher) {
      if (is(attacher, 'bpmn:BoundaryEvent') && !memberIds[attacher.id]) {
        memberIds[attacher.id] = true;
        memberList.push(attacher);
        boundaryEvents.push(attacher);
      }
    });
  });

  var members = {};

  memberList.forEach(function(member) {
    members[member.id] = member;
  });

  // classify every connection touching a member
  var internalFlows = [];
  var externalIncoming = [];
  var externalOutgoing = [];
  var illegalConnections = [];

  function classify(connection, via) {
    if (!is(connection, 'bpmn:SequenceFlow')) {
      if (illegalConnections.indexOf(connection) === -1) {
        illegalConnections.push(connection);
      }

      return;
    }

    var other = via === 'incoming' ? connection.source : connection.target;
    var internal = other && members[other.id];

    if (internal) {
      if (internalFlows.indexOf(connection) === -1) {
        internalFlows.push(connection);
      }
    } else if (via === 'incoming') {
      externalIncoming.push(connection);
    } else {
      externalOutgoing.push(connection);
    }
  }

  memberList.forEach(function(member) {
    member.incoming.forEach(function(connection) {
      classify(connection, 'incoming');
    });

    member.outgoing.forEach(function(connection) {
      classify(connection, 'outgoing');
    });
  });

  if (illegalConnections.length) {
    reject(
      'NON_SEQUENCE_FLOW',
      '片段涉及非 SequenceFlow 连线 (DataAssociation / MessageFlow / Association 等)',
      illegalConnections
    );
  }

  // a boundary event branch leaving the fragment is never a valid exit
  var boundaryExits = externalOutgoing.filter(function(connection) {
    return is(connection.source, 'bpmn:BoundaryEvent');
  });

  if (boundaryExits.length) {
    reject(
      'UNCLOSED_BOUNDARY_BRANCH',
      '边界事件的异常分支通向片段外部, 片段不闭合',
      boundaryExits.concat(memberList)
    );
  }

  if (externalIncoming.length !== 1) {
    reject(
      'INVALID_BOUNDARIES',
      '完整片段必须恰有一条外部 SequenceFlow 进入, 当前为 ' + externalIncoming.length,
      externalIncoming.concat(memberList)
    );
  }

  if (externalOutgoing.length !== 1) {
    reject(
      'INVALID_BOUNDARIES',
      '完整片段必须恰有一条外部 SequenceFlow 离开, 当前为 ' + externalOutgoing.length,
      externalOutgoing.concat(memberList)
    );
  }

  var inbound = externalIncoming[0];
  var outbound = externalOutgoing[0];
  var entryNode = inbound.target;
  var exitNode = outbound.source;

  // connectivity: host -> boundary event counts as a reachable relation.
  // The unique external incoming / outgoing flows define the fragment entry
  // and exit; every member must be reachable from the entry and be able to
  // reach the exit (exception branches included).
  var adjacency = {};

  function addEdge(from, to) {
    if (!adjacency[from.id]) {
      adjacency[from.id] = [];
    }

    if (adjacency[from.id].indexOf(to) === -1) {
      adjacency[from.id].push(to);
    }
  }

  internalFlows.forEach(function(connection) {
    addEdge(connection.source, connection.target);
  });

  boundaryEvents.forEach(function(boundaryEvent) {
    addEdge(boundaryEvent.host, boundaryEvent);
  });

  function bfs(start) {
    var visited = {};
    var queue = [ start ];

    while (queue.length) {
      var current = queue.shift();

      if (visited[current.id]) {
        continue;
      }

      visited[current.id] = true;

      (adjacency[current.id] || []).forEach(function(next) {
        queue.push(next);
      });
    }

    return visited;
  }

  var reachableFromEntry = bfs(entryNode);

  var unreachable = memberList.filter(function(member) {
    return !reachableFromEntry[member.id];
  });

  if (unreachable.length) {
    reject('NOT_REACHABLE_FROM_ENTRY', '存在无法从片段入口到达的成员 (含异常分支)', unreachable);
  }

  var reverse = {};

  Object.keys(adjacency).forEach(function(sourceId) {
    adjacency[sourceId].forEach(function(target) {
      if (!reverse[target.id]) {
        reverse[target.id] = [];
      }

      reverse[target.id].push(members[sourceId]);
    });
  });

  function bfsBack(start) {
    var visited = {};
    var queue = [ start ];

    while (queue.length) {
      var current = queue.shift();

      if (visited[current.id]) {
        continue;
      }

      visited[current.id] = true;

      (reverse[current.id] || []).forEach(function(next) {
        queue.push(next);
      });
    }

    return visited;
  }

  var canReachExit = bfsBack(exitNode);

  var deadEnds = memberList.filter(function(member) {
    return !canReachExit[member.id];
  });

  if (deadEnds.length) {
    reject('CANNOT_REACH_EXIT', '存在无法到达片段出口的成员 (含异常分支)', deadEnds);
  }

  return {
    container: container,
    members: memberList,
    boundaryEvents: boundaryEvents,
    internalFlows: internalFlows,
    inbound: inbound,
    outbound: outbound,
    entryNode: entryNode,
    exitNode: exitNode
  };
}


// refactor handler ///////////////////////////////////////////////////////////

function ExtractRefactorHandler(injector) {
  this._injector = injector;
  this._deps = null;
}

ExtractRefactorHandler.$inject = [ 'injector' ];

ExtractRefactorHandler.prototype._services = function() {
  if (!this._deps) {
    this._deps = {
      canvas: this._injector.get('canvas'),
      elementFactory: this._injector.get('elementFactory'),
      bpmnUpdater: this._injector.get('bpmnUpdater'),
      layouter: this._injector.get('layouter'),
      connectionDocking: this._injector.get('connectionDocking')
    };
  }

  return this._deps;
};

ExtractRefactorHandler.prototype.execute = function(context) {
  var deps = this._services();

  if (!context.prepared) {
    this._prepare(context);
  }

  return this._apply(context, deps);
};

ExtractRefactorHandler.prototype.revert = function(context) {
  var deps = this._services();

  this._undo(context, deps);

  return context.allTouched;
};

/**
 * Create the new elements once and snapshot every original location. Runs on
 * the first execute only, so redo reuses the same ids and snapshots.
 */
ExtractRefactorHandler.prototype._prepare = function(context) {
  var deps = this._services();
  var plan = context.plan;

  // snapshots of the original containment and geometry
  var shapeLocations = {};
  var labelLocations = {};
  var flowLocations = {};

  plan.members.forEach(function(member) {
    shapeLocations[member.id] = {
      parent: member.parent,
      index: member.parent.children.indexOf(member)
    };

    if (member.label) {
      labelLocations[member.label.id] = {
        parent: member.label.parent,
        index: member.label.parent.children.indexOf(member.label)
      };
    }
  });

  plan.internalFlows.forEach(function(connection) {
    flowLocations[connection.id] = {
      parent: connection.parent,
      index: connection.parent.children.indexOf(connection),
      waypoints: cloneWaypoints(connection)
    };

    if (connection.label) {
      labelLocations[connection.label.id] = {
        parent: connection.label.parent,
        index: connection.label.parent.children.indexOf(connection.label)
      };
    }
  });

  // frame bounds enclose members, labels and internal flow waypoints
  var bbox = null;

  plan.members.forEach(function(member) {
    bbox = unionBBox(bbox, shapeBBox(member));

    if (member.label) {
      bbox = unionBBox(bbox, shapeBBox(member.label));
    }
  });

  plan.internalFlows.forEach(function(connection) {
    bbox = unionBBox(bbox, pointsBBox(connection.waypoints));

    if (connection.label) {
      bbox = unionBBox(bbox, shapeBBox(connection.label));
    }
  });

  var bounds = {
    x: Math.round(bbox.x - PAD.left),
    y: Math.round(bbox.y - PAD.top),
    width: Math.round(bbox.width + PAD.left + PAD.right),
    height: Math.round(bbox.height + PAD.top + PAD.bottom)
  };

  var subProcess = deps.elementFactory.createShape({
    type: 'bpmn:SubProcess',
    isExpanded: true
  });

  Object.assign(subProcess, bounds);

  var entryAt = mid(plan.entryNode);
  var exitAt = mid(plan.exitNode);

  var startEvent = deps.elementFactory.createShape({ type: 'bpmn:StartEvent' });
  var endEvent = deps.elementFactory.createShape({ type: 'bpmn:EndEvent' });

  Object.assign(startEvent, {
    x: bounds.x + 40,
    y: Math.round(entryAt.y - startEvent.height / 2)
  });

  Object.assign(endEvent, {
    x: bounds.x + bounds.width - 40 - endEvent.width,
    y: Math.round(exitAt.y - endEvent.height / 2)
  });

  var bridgeIn = deps.elementFactory.createConnection({ type: 'bpmn:SequenceFlow' });
  var bridgeOut = deps.elementFactory.createConnection({ type: 'bpmn:SequenceFlow' });

  Object.assign(context, {
    prepared: true,
    bounds: bounds,
    subProcess: subProcess,
    startEvent: startEvent,
    endEvent: endEvent,
    bridgeIn: bridgeIn,
    bridgeOut: bridgeOut,
    shapeLocations: shapeLocations,
    labelLocations: labelLocations,
    flowLocations: flowLocations,
    externalSnapshot: {
      inboundWaypoints: cloneWaypoints(plan.inbound),
      outboundWaypoints: cloneWaypoints(plan.outbound),
      condition: plan.outbound.businessObject.conditionExpression || null,
      exitDefault: plan.exitNode.businessObject.default || null
    }
  });
};

ExtractRefactorHandler.prototype._layout = function(deps, connection, hints) {
  connection.waypoints = deps.layouter.layoutConnection(connection, hints);
  connection.waypoints = deps.connectionDocking.getCroppedWaypoints(connection);

  deps.bpmnUpdater.updateConnectionWaypoints(connection);
};

ExtractRefactorHandler.prototype._apply = function(context, deps) {
  var plan = context.plan;
  var canvas = deps.canvas;
  var updater = deps.bpmnUpdater;

  var subProcess = context.subProcess;
  var startEvent = context.startEvent;
  var endEvent = context.endEvent;
  var bridgeIn = context.bridgeIn;
  var bridgeOut = context.bridgeOut;
  var snapshot = context.externalSnapshot;

  var allTouched = [];

  function touch(element) {
    if (element && allTouched.indexOf(element) === -1) {
      allTouched.push(element);
    }
  }

  // (1) create the new frame in the outer container
  canvas.addShape(subProcess, plan.container);
  updater.updateParent(subProcess, null);
  updater.updateBounds(subProcess);
  touch(subProcess);

  // (2) move member shapes into the frame; boundary events keep host links
  plan.members.forEach(function(member) {
    var label = member.label;

    canvas.removeShape(member);
    canvas.addShape(member, subProcess);
    updater.updateParent(member, context.shapeLocations[member.id].parent);
    updater.updateBounds(member);
    touch(member);

    if (label) {
      canvas.removeShape(label);
      canvas.addShape(label, subProcess);
      touch(label);
    }
  });

  // (3) move internal sequence flows, waypoints and labels stay unchanged
  plan.internalFlows.forEach(function(connection) {
    var label = connection.label;

    canvas.removeConnection(connection);
    canvas.addConnection(connection, subProcess);
    updater.updateParent(connection, context.flowLocations[connection.id].parent);
    updater.updateConnectionWaypoints(connection);
    touch(connection);

    if (label) {
      canvas.removeShape(label);
      canvas.addShape(label, subProcess);
      touch(label);
    }
  });

  // (4) new plain start and end events
  canvas.addShape(startEvent, subProcess);
  updater.updateParent(startEvent, null);
  updater.updateBounds(startEvent);
  touch(startEvent);

  canvas.addShape(endEvent, subProcess);
  updater.updateParent(endEvent, null);
  updater.updateBounds(endEvent);
  touch(endEvent);

  // (5) internal bridge flows
  bridgeIn.source = startEvent;
  bridgeIn.target = plan.entryNode;
  bridgeIn.waypoints = [ mid(startEvent), mid(plan.entryNode) ];

  canvas.addConnection(bridgeIn, subProcess);
  updater.updateParent(bridgeIn, null);
  updater.updateConnection({ connection: bridgeIn });
  this._layout(deps, bridgeIn);
  bridgeIn.di.sourceElement = startEvent.di;
  bridgeIn.di.targetElement = plan.entryNode.di;
  touch(bridgeIn);

  bridgeOut.source = plan.exitNode;
  bridgeOut.target = endEvent;
  bridgeOut.waypoints = [ mid(plan.exitNode), mid(endEvent) ];

  canvas.addConnection(bridgeOut, subProcess);
  updater.updateParent(bridgeOut, null);
  updater.updateConnection({ connection: bridgeOut });
  this._layout(deps, bridgeOut);
  bridgeOut.di.sourceElement = plan.exitNode.di;
  bridgeOut.di.targetElement = endEvent.di;
  touch(bridgeOut);

  // (6) rewire the external flows onto the frame
  var inbound = plan.inbound;
  var outbound = plan.outbound;

  inbound.target = subProcess;
  updater.updateConnection({ connection: inbound });
  this._layout(deps, inbound, {
    connectionEnd: mid(plan.entryNode)
  });
  touch(inbound);

  outbound.source = subProcess;
  updater.updateConnection({ connection: outbound });

  // move the exit condition expression onto the internal bridge
  if (snapshot.condition) {
    outbound.businessObject.set('conditionExpression', undefined);
    bridgeOut.businessObject.set('conditionExpression', snapshot.condition);
    snapshot.condition.$parent = bridgeOut.businessObject;
  }

  // redirect the source default from the external flow to the internal bridge
  if (snapshot.exitDefault === outbound.businessObject) {
    plan.exitNode.businessObject.set('default', bridgeOut.businessObject);
  }

  this._layout(deps, outbound, {
    connectionStart: mid(plan.exitNode)
  });
  touch(outbound);

  context.allTouched = allTouched;

  return allTouched;
};

ExtractRefactorHandler.prototype._undo = function(context, deps) {
  var plan = context.plan;
  var canvas = deps.canvas;
  var updater = deps.bpmnUpdater;

  var subProcess = context.subProcess;
  var startEvent = context.startEvent;
  var endEvent = context.endEvent;
  var bridgeIn = context.bridgeIn;
  var bridgeOut = context.bridgeOut;
  var snapshot = context.externalSnapshot;

  var inbound = plan.inbound;
  var outbound = plan.outbound;

  // (1) restore default and condition expression
  if (snapshot.exitDefault === outbound.businessObject) {
    plan.exitNode.businessObject.set('default', outbound.businessObject);
  }

  if (snapshot.condition) {
    bridgeOut.businessObject.set('conditionExpression', undefined);
    outbound.businessObject.set('conditionExpression', snapshot.condition);
    snapshot.condition.$parent = outbound.businessObject;
  }

  // (2) restore external flow endpoints and original waypoints
  outbound.source = plan.exitNode;
  updater.updateConnection({ connection: outbound });
  outbound.waypoints = clonePoints(snapshot.outboundWaypoints);
  updater.updateConnectionWaypoints(outbound);

  inbound.target = plan.entryNode;
  updater.updateConnection({ connection: inbound });
  inbound.waypoints = clonePoints(snapshot.inboundWaypoints);
  updater.updateConnectionWaypoints(inbound);

  // (3) remove bridge flows
  canvas.removeConnection(bridgeIn);
  updater.updateParent(bridgeIn, subProcess);

  canvas.removeConnection(bridgeOut);
  updater.updateParent(bridgeOut, subProcess);

  // (4) remove new events
  canvas.removeShape(endEvent);
  updater.updateParent(endEvent, subProcess);

  canvas.removeShape(startEvent);
  updater.updateParent(startEvent, subProcess);

  // (5) move internal flows and their labels back
  plan.internalFlows.forEach(function(connection) {
    var location = context.flowLocations[connection.id];
    var label = connection.label;

    canvas.removeConnection(connection);
    canvas.addConnection(connection, location.parent, location.index);
    updater.updateParent(connection, subProcess);
    connection.waypoints = clonePoints(location.waypoints);
    updater.updateConnectionWaypoints(connection);

    if (label && context.labelLocations[label.id]) {
      var labelLocation = context.labelLocations[label.id];

      canvas.removeShape(label);
      canvas.addShape(label, labelLocation.parent, labelLocation.index);
    }
  });

  // (6) move member shapes and their labels back, host references are untouched
  plan.members.forEach(function(member) {
    var location = context.shapeLocations[member.id];
    var label = member.label;

    canvas.removeShape(member);
    canvas.addShape(member, location.parent, location.index);
    updater.updateParent(member, subProcess);
    updater.updateBounds(member);

    if (label && context.labelLocations[label.id]) {
      var labelLocation = context.labelLocations[label.id];

      canvas.removeShape(label);
      canvas.addShape(label, labelLocation.parent, labelLocation.index);
    }
  });

  // (7) remove the empty frame
  canvas.removeShape(subProcess);
  updater.updateParent(subProcess, plan.container);
};


// service ///////////////////////////////////////////////////////////////////

/**
 * @param {import('diagram-js/lib/command/CommandStack').default} commandStack
 * @param {import('diagram-js/lib/core/EventBus').default} eventBus
 * @param {import('diagram-js/lib/features/selection/Selection').default} selection
 * @param {import('didi').Injector} injector
 */
function ExtractSubProcess(commandStack, eventBus, selection, injector) {
  commandStack.register(COMMAND, new ExtractRefactorHandler(injector));

  this._commandStack = commandStack;
  this._eventBus = eventBus;
  this._selection = selection;
}

ExtractSubProcess.$inject = [
  'commandStack',
  'eventBus',
  'selection',
  'injector'
];

/**
 * Extract the given fragment into a new expanded SubProcess.
 *
 * All validation happens before any mutation: when validation rejects the
 * selection, the diagram, the serialized XML and the undo stack are unchanged.
 *
 * @param {Element[]} elements selected shapes
 *
 * @return {Shape} the newly created SubProcess shape
 */
ExtractSubProcess.prototype.extract = function(elements) {
  var selection = (elements || []).filter(Boolean);
  var plan = createPlan(selection);

  var context = { plan: plan };

  this._commandStack.execute(COMMAND, context);

  var subProcess = context.subProcess;

  if (this._selection) {
    this._selection.select(subProcess);
  }

  this._eventBus.fire('extractSubProcess.executed', {
    subProcess: subProcess,
    context: context
  });

  return subProcess;
};


// context pad provider //////////////////////////////////////////////////////

function ExtractContextPadProvider(contextPad, translate, extractSubProcess) {
  contextPad.registerProvider(this);

  this._extractSubProcess = extractSubProcess;

  this._translate = translate || function(value) {
    return value;
  };
}

ExtractContextPadProvider.$inject = [
  'contextPad',
  'translate',
  'extractSubProcess'
];

ExtractContextPadProvider.prototype.getMultiElementContextPadEntries = function(elements) {
  var self = this;

  if (!elements || elements.length < 2) {
    return {};
  }

  return {
    'extract-sub-process': {
      group: 'model',
      className: 'bpmn-icon-subprocess-expanded',
      title: self._translate('抽取子流程'),
      action: {
        click: function(event, selectedElements) {
          try {
            self._extractSubProcess.extract(selectedElements);
          } catch (error) {
            // surface validation reasons without breaking the open pad
            console.error('[extractSubProcess]', error);
          }
        }
      }
    }
  };
};


// module ////////////////////////////////////////////////////////////////////

var extension = {
  __init__: [ 'extractSubProcessContextPad' ],
  extractSubProcess: [ 'type', ExtractSubProcess ],
  extractSubProcessContextPad: [ 'type', ExtractContextPadProvider ]
};

export { ExtractSubProcess, ExtractContextPadProvider, ExtractRefactorHandler, createPlan, COMMAND };

export default extension;

/**
 * Feature cases for the extract-sub-process extension.
 *
 * `run(check, api)` is executed by task_support/feature.html inside a real
 * browser. `api.extension` is the additional module, `api.createWorkspace` the
 * shared diagram builder and `api.BpmnJS` the modeler constructor.
 *
 * Every meaningful expectation goes through `check(condition, message)`.
 */

var EVENT_SIZE = 36;


// small builders ////////////////////////////////////////////////////////////

function createModeler(api) {
  var container = document.createElement('div');

  container.style.width = '1000px';
  container.style.height = '650px';
  document.body.appendChild(container);

  var modeler = new api.BpmnJS({
    container: container,
    additionalModules: [ api.extension ]
  });

  return modeler.createDiagram().then(function() {
    return modeler;
  });
}

function services(modeler) {
  return {
    modeler: modeler,
    canvas: modeler.get('canvas'),
    reg: modeler.get('elementRegistry'),
    modeling: modeler.get('modeling'),
    moddle: modeler.get('moddle'),
    stack: modeler.get('commandStack'),
    selection: modeler.get('selection'),
    contextPad: modeler.get('contextPad'),
    extract: modeler.get('extractSubProcess')
  };
}

function shape(modeling, root, type, x, y, attrs) {
  return modeling.createShape(Object.assign({ type: type }, attrs || {}), { x: x, y: y }, root);
}

function task(modeling, root, x, y, name) {
  var element = shape(modeling, root, 'bpmn:Task', x, y);

  if (name) {
    modeling.updateProperties(element, { name: name });
  }

  return element;
}

function gateway(modeling, root, x, y, type) {
  return shape(modeling, root, type || 'bpmn:ExclusiveGateway', x, y);
}

function endEvent(modeling, root, x, y) {
  return shape(modeling, root, 'bpmn:EndEvent', x, y);
}

function boundaryEvent(modeling, host, dx, dy) {
  var position = {
    x: host.x + host.width + dx,
    y: host.y + host.height / 2 + dy
  };

  return modeling.createShape(
    { type: 'bpmn:BoundaryEvent' },
    position,
    host,
    { attach: true }
  );
}

function condition(modeling, moddle, connection, body) {
  var expression = moddle.create('bpmn:FormalExpression', { body: body });

  expression.$parent = connection.businessObject;

  modeling.updateProperties(connection, { conditionExpression: expression });

  return expression;
}

function setDefault(modeling, gatewayElement, connection) {
  modeling.updateProperties(gatewayElement, { default: connection });
}

function xml(modeler) {
  return modeler.saveXML({ format: true }).then(function(result) {
    return result.xml;
  });
}

function stackSize(stack) {
  return stack._stack.length;
}


// cases /////////////////////////////////////////////////////////////////////

export async function run(check, api) {

  // (1) plain two-task fragment ////////////////////////////////////////////

  {
    var modeler = await createModeler(api);
    var s = services(modeler);
    var root = s.canvas.getRootElement();

    var a = task(s.modeling, root, 320, 180, 'Review');
    var b = task(s.modeling, root, 500, 180, 'Approve');
    var end = endEvent(s.modeling, root, 680, 180);

    var start = s.reg.getAll().find(function(e) {
      return e.type === 'bpmn:StartEvent';
    });

    var inbound = s.modeling.connect(start, a);
    var inner = s.modeling.connect(a, b);
    var outbound = s.modeling.connect(b, end);

    s.modeling.updateProperties(inbound, { name: 'in' });
    s.modeling.updateProperties(outbound, { name: 'out' });

    var savedA = a;
    var savedB = b;
    var savedInner = inner;
    var savedInbound = inbound;
    var savedOutbound = outbound;
    var innerWaypoints = inner.waypoints.map(function(p) {
      return { x: p.x, y: p.y };
    });
    var aBounds = { x: a.x, y: a.y };

    var subProcess = s.extract.extract([ a, b ]);

    check(subProcess && subProcess.type === 'bpmn:SubProcess', 'returns new SubProcess shape');
    check(subProcess.businessObject.$parent === root.businessObject, 'sub process contained in Process');
    check(subProcess.parent === root, 'sub process visually parented to root');
    check(subProcess.collapsed === false, 'sub process is expanded');

    check(a.parent === subProcess && b.parent === subProcess, 'members visually moved into sub process');
    check(a.businessObject.$parent === subProcess.businessObject, 'member BO containment moved');
    check(b.businessObject.$parent === subProcess.businessObject, 'second member BO containment moved');
    check(inner.parent === subProcess, 'internal flow visually moved');
    check(inner.businessObject.$parent === subProcess.businessObject, 'internal flow BO containment moved');

    check(inbound === savedInbound && outbound === savedOutbound, 'external flow objects kept');
    check(inbound.target === subProcess, 'inbound targets sub process');
    check(outbound.source === subProcess, 'outbound sources from sub process');
    check(inbound.businessObject.targetRef === subProcess.businessObject, 'inbound targetRef updated');
    check(outbound.businessObject.sourceRef === subProcess.businessObject, 'outbound sourceRef updated');
    check(inbound.businessObject.name === 'in' && outbound.businessObject.name === 'out', 'external flow names kept');
    check(inbound.di.bpmnElement === inbound.businessObject, 'external flow DI kept');
    check(inbound.parent === root && outbound.parent === root, 'external flows stay at outer level');

    var children = subProcess.children;
    var startEvents = children.filter(function(e) {
      return e.type === 'bpmn:StartEvent';
    });
    var endEvents = children.filter(function(e) {
      return e.type === 'bpmn:EndEvent';
    });

    check(startEvents.length === 1 && endEvents.length === 1, 'one new StartEvent and EndEvent');

    var bridgeIn = startEvents[0].outgoing[0];
    var bridgeOut = endEvents[0].incoming[0];

    check(bridgeIn && bridgeIn.type === 'bpmn:SequenceFlow', 'internal entry bridge created');
    check(bridgeOut && bridgeOut.type === 'bpmn:SequenceFlow', 'internal exit bridge created');
    check(bridgeIn.source === startEvents[0] && bridgeIn.target === a, 'entry bridge wiring');
    check(bridgeOut.source === b && bridgeOut.target === endEvents[0], 'exit bridge wiring');
    check(bridgeIn.businessObject.$parent === subProcess.businessObject, 'entry bridge containment');
    check(bridgeOut.businessObject.$parent === subProcess.businessObject, 'exit bridge containment');
    check(bridgeIn.businessObject.sourceRef === startEvents[0].businessObject, 'entry bridge sourceRef');
    check(bridgeIn.businessObject.targetRef === a.businessObject, 'entry bridge targetRef');
    check(bridgeOut.businessObject.sourceRef === b.businessObject, 'exit bridge sourceRef');
    check(bridgeOut.businessObject.targetRef === endEvents[0].businessObject, 'exit bridge targetRef');
    check(a.incoming.indexOf(bridgeIn) !== -1 && startEvents[0].outgoing.indexOf(bridgeIn) !== -1, 'incoming/outgoing lists wired');

    // geometry: members keep world coordinates, frame encloses them
    check(a.x === aBounds.x && a.y === aBounds.y, 'member keeps world position');
    check(a === savedA && b === savedB && inner === savedInner, 'original element identity kept');
    check(inner.waypoints.length === innerWaypoints.length, 'internal waypoint count kept');
    check(inner.waypoints.every(function(p, i) {
      return Math.round(p.x) === Math.round(innerWaypoints[i].x) &&
             Math.round(p.y) === Math.round(innerWaypoints[i].y);
    }), 'internal waypoints keep world coordinates');
    check(subProcess.x < a.x && subProcess.y < a.y, 'frame wraps content (top-left)');
    check(subProcess.x + subProcess.width > b.x + b.width, 'frame wraps content (right)');
    check(subProcess.y + subProcess.height > b.y + b.height, 'frame wraps content (bottom)');

    // (6) undo / redo on the basic case
    var subId = subProcess.id;
    var startId = startEvents[0].id;
    var endId = endEvents[0].id;
    var bridgeInId = bridgeIn.id;
    var bridgeOutId = bridgeOut.id;

    s.stack.undo();

    check(!s.reg.get(subId), 'undo removes sub process');
    check(!s.reg.get(startId) && !s.reg.get(bridgeInId), 'undo removes new inner elements');
    check(s.reg.get(a.id) === savedA, 'undo restores original member object');
    check(a.businessObject.$parent === root.businessObject, 'undo restores member containment');
    check(inner.businessObject.$parent === root.businessObject, 'undo restores flow containment');
    check(inbound.target === a, 'undo restores inbound endpoint');
    check(outbound.source === b, 'undo restores outbound endpoint');
    check(inbound.businessObject.targetRef === a.businessObject, 'undo restores inbound targetRef');
    check(outbound.businessObject.sourceRef === b.businessObject, 'undo restores outbound sourceRef');
    check(a.incoming.indexOf(inbound) !== -1, 'undo restores incoming list');
    check(inner.waypoints.every(function(p, i) {
      return Math.round(p.x) === Math.round(innerWaypoints[i].x) &&
             Math.round(p.y) === Math.round(innerWaypoints[i].y);
    }), 'undo restores internal waypoints');

    s.stack.redo();

    check(s.reg.get(subId) === subProcess, 'redo reuses same sub process object and id');
    check(s.reg.get(startId) === startEvents[0], 'redo reuses same start event id');
    check(s.reg.get(endId) === endEvents[0], 'redo reuses same end event id');
    check(s.reg.get(bridgeInId) === bridgeIn && s.reg.get(bridgeOutId) === bridgeOut, 'redo reuses bridge ids');
    check(a.businessObject.$parent === subProcess.businessObject, 'redo restores containment');
    check(inbound.target === subProcess && outbound.source === subProcess, 'redo restores external wiring');
    check(s.stack.canRedo() === false, 'nothing left to redo');

    modeler.destroy();
  }

  // (2) internal conditional branch, exit condition and default ////////////

  {
    var modeler = await createModeler(api);
    var s = services(modeler);
    var root = s.canvas.getRootElement();
    var start = s.reg.getAll().find(function(e) {
      return e.type === 'bpmn:StartEvent';
    });

    var g0 = gateway(s.modeling, root, 200, 300);
    var gw = gateway(s.modeling, root, 360, 300);
    var t1 = task(s.modeling, root, 520, 180);
    var t2 = task(s.modeling, root, 680, 300);
    var end = endEvent(s.modeling, root, 860, 300);

    s.modeling.connect(start, g0);
    var inbound = s.modeling.connect(g0, gw);
    var branchCond = s.modeling.connect(gw, t1);
    var branchDefault = s.modeling.connect(gw, t2);
    s.modeling.connect(t1, t2);
    var outbound = s.modeling.connect(t2, end);

    var cIn = condition(s.modeling, s.moddle, inbound, '${in}');
    var c1 = condition(s.modeling, s.moddle, branchCond, '${x > 1}');
    var cExit = condition(s.modeling, s.moddle, outbound, '${done}');

    setDefault(s.modeling, gw, branchDefault);

    var subProcess = s.extract.extract([ gw, t1, t2 ]);

    check(inbound.businessObject.conditionExpression === cIn, 'inbound condition untouched');
    check(branchCond.businessObject.conditionExpression === c1, 'internal condition object kept');
    check(c1.$parent === branchCond.businessObject, 'internal condition $parent kept');
    check(gw.businessObject.default === branchDefault.businessObject, 'internal gateway default kept');

    var innerEnd = subProcess.children.filter(function(e) {
      return e.type === 'bpmn:EndEvent';
    })[0];
    var bridgeOut = innerEnd.incoming[0];

    check(bridgeOut.businessObject.conditionExpression === cExit, 'exit condition moved to internal bridge');
    check(cExit.$parent === bridgeOut.businessObject, 'moved condition $parent updated');
    check(!outbound.businessObject.conditionExpression, 'external exit flow lost its condition');
    check(subProcess.businessObject.default === undefined, 'sub process gets no default');

    s.stack.undo();

    check(outbound.businessObject.conditionExpression === cExit, 'undo restores exit condition');
    check(cExit.$parent === outbound.businessObject, 'undo restores condition $parent');
    check(s.reg.get(bridgeOut.id) === undefined, 'undo removes the internal bridge');

    modeler.destroy();
  }

  // (2b) exit node default is redirected to the internal bridge /////////////

  {
    var modeler = await createModeler(api);
    var s = services(modeler);
    var root = s.canvas.getRootElement();
    var start = s.reg.getAll().find(function(e) {
      return e.type === 'bpmn:StartEvent';
    });

    var t1 = task(s.modeling, root, 320, 180);
    var g2 = gateway(s.modeling, root, 500, 180);
    var end = endEvent(s.modeling, root, 680, 180);

    s.modeling.connect(start, t1);
    s.modeling.connect(t1, g2);
    var outbound = s.modeling.connect(g2, end);

    setDefault(s.modeling, g2, outbound);

    check(g2.businessObject.default === outbound.businessObject, 'fixture default wired');

    var subProcess = s.extract.extract([ t1, g2 ]);

    var innerEnd = subProcess.children.filter(function(e) {
      return e.type === 'bpmn:EndEvent';
    })[0];
    var bridgeOut = innerEnd.incoming[0];

    check(g2.businessObject.default === bridgeOut.businessObject, 'default redirected to internal bridge');
    check(g2.businessObject.default !== outbound.businessObject, 'external flow no longer the default');
    check(subProcess.businessObject.default === undefined, 'sub process has no default of its own');

    s.stack.undo();

    check(g2.businessObject.default === outbound.businessObject, 'undo restores original default');

    modeler.destroy();
  }

  // (3) boundary events travel with their host /////////////////////////////

  {
    var modeler = await createModeler(api);
    var s = services(modeler);
    var root = s.canvas.getRootElement();
    var start = s.reg.getAll().find(function(e) {
      return e.type === 'bpmn:StartEvent';
    });

    var t1 = task(s.modeling, root, 320, 220);
    var t2 = task(s.modeling, root, 560, 220);
    var end = endEvent(s.modeling, root, 760, 220);

    var boundary = boundaryEvent(s.modeling, t1, EVENT_SIZE / 2, 0);

    s.modeling.connect(start, t1);
    s.modeling.connect(t1, t2);
    var exceptionFlow = s.modeling.connect(boundary, t2);
    s.modeling.connect(t2, end);

    check(boundary.host === t1, 'fixture boundary attached');
    check(boundary.businessObject.attachedToRef === t1.businessObject, 'fixture attachedToRef');

    var savedBoundary = boundary;
    var subProcess = s.extract.extract([ t1, t2 ]);

    check(subProcess.children.indexOf(boundary) !== -1, 'boundary auto included');
    check(boundary === savedBoundary, 'boundary object identity kept');
    check(boundary.host === t1, 'boundary stays attached to its host');
    check(boundary.businessObject.attachedToRef === t1.businessObject, 'attachedToRef kept');
    check(boundary.businessObject.$parent === subProcess.businessObject, 'boundary containment moved');
    check(exceptionFlow.businessObject.$parent === subProcess.businessObject, 'exception flow moved inside');
    check(exceptionFlow.source === boundary && exceptionFlow.target === t2, 'exception flow wiring kept');
    check(t1.attachers.indexOf(boundary) !== -1, 'host attacher list kept');

    // XML round trip for the boundary case
    var savedXml = await xml(modeler);
    var reloaded = new api.BpmnJS({ container: document.createElement('div') });

    await reloaded.importXML(savedXml);

    var r2 = services(reloaded);
    var spBo = r2.reg.get(subProcess.id).businessObject;
    var boundaryBo = r2.reg.get(boundary.id).businessObject;
    var hostBo = r2.reg.get(t1.id).businessObject;

    check(boundaryBo.$parent === spBo, 'reloaded boundary containment');
    check(boundaryBo.attachedToRef === hostBo, 'reloaded attachedToRef');
    check(spBo.flowElements.some(function(fe) {
      return fe.id === exceptionFlow.id;
    }), 'reloaded exception flow inside sub process');

    reloaded.destroy();
    modeler.destroy();
  }

  // (4) rejections leave diagram, XML and undo stack untouched //////////////

  async function expectRejected(label, selection, reason, fixture) {
    var modeler = await createModeler(api);
    var s = services(modeler);
    var built = fixture(s);
    var beforeXml = await xml(modeler);
    var beforeStack = stackSize(s.stack);
    var beforeIds = s.reg.getAll().map(function(e) {
      return e.id;
    }).sort();

    var threw = null;

    try {
      s.extract.extract(selection(s, built));
    } catch (error) {
      threw = error;
    }

    check(threw instanceof Error, label + ' throws');
    check(threw && threw.reason === reason, label + ' reason ' + reason + ' got ' + (threw && threw.reason));
    check(threw && Array.isArray(threw.elementIds), label + ' reports element ids');
    check(label === 'empty selection' || threw.elementIds.length > 0, label + ' names the offending element ids');

    var afterXml = await xml(modeler);
    var afterIds = s.reg.getAll().map(function(e) {
      return e.id;
    }).sort();

    check(afterXml === beforeXml, label + ' XML unchanged');
    check(stackSize(s.stack) === beforeStack, label + ' undo stack unchanged');
    check(JSON.stringify(afterIds) === JSON.stringify(beforeIds), label + ' registry unchanged');

    modeler.destroy();
  }

  function basicFragment(s) {
    var root = s.canvas.getRootElement();
    var start = s.reg.getAll().find(function(e) {
      return e.type === 'bpmn:StartEvent';
    });
    var a = task(s.modeling, root, 320, 180);
    var b = task(s.modeling, root, 500, 180);
    var end = endEvent(s.modeling, root, 680, 180);

    s.modeling.connect(start, a);
    s.modeling.connect(a, b);
    s.modeling.connect(b, end);

    return { root: root, start: start, a: a, b: b, end: end };
  }

  await expectRejected('empty selection', function() {
    return [];
  }, 'EMPTY_SELECTION', basicFragment);

  await expectRejected('single node', function(s, f) {
    return [ f.a ];
  }, 'NOT_ENOUGH_ELEMENTS', basicFragment);

  await expectRejected('duplicate nodes', function(s, f) {
    return [ f.a, f.a ];
  }, 'DUPLICATE_ELEMENT', basicFragment);

  await expectRejected('boundary selected directly', function(s, f) {
    var boundary = boundaryEvent(s.modeling, f.a, EVENT_SIZE / 2, 0);

    return [ boundary, f.b ];
  }, 'BOUNDARY_EVENT_SELECTED', basicFragment);

  await expectRejected('two external entries', function(s, f) {
    var secondStart = shape(s.modeling, f.root, 'bpmn:StartEvent', 320, 60);

    s.modeling.connect(secondStart, f.a);

    return [ f.a, f.b ];
  }, 'INVALID_BOUNDARIES', basicFragment);

  await expectRejected('unclosed boundary branch', function(s, f) {
    var boundary = boundaryEvent(s.modeling, f.a, EVENT_SIZE / 2, 0);
    var outside = task(s.modeling, f.root, 760, 360);

    s.modeling.connect(boundary, outside);

    return [ f.a, f.b ];
  }, 'UNCLOSED_BOUNDARY_BRANCH', basicFragment);

  await expectRejected('nested sub process', function(s, f) {
    var sub = shape(s.modeling, f.root, 'bpmn:SubProcess', 760, 180, { isExpanded: true });

    return [ f.a, sub ];
  }, 'NESTED_SUB_PROCESS', basicFragment);

  await expectRejected('call activity', function(s, f) {
    var call = shape(s.modeling, f.root, 'bpmn:CallActivity', 760, 180);

    return [ f.a, call ];
  }, 'CALL_ACTIVITY', basicFragment);

  await expectRejected('cross container', function(s) {
    var root = s.canvas.getRootElement();
    var outer = task(s.modeling, root, 300, 160);
    var sub = shape(s.modeling, root, 'bpmn:SubProcess', 600, 300, { isExpanded: true });
    var inner = task(s.modeling, sub, 620, 320);

    return [ outer, inner ];
  }, 'CROSS_CONTAINER', function() {
    return null;
  });

  await expectRejected('lane / participant member', function(s) {
    var root = s.canvas.getRootElement();
    var participant = s.modeling.createShape(
      { type: 'bpmn:Participant', isExpanded: true, width: 700, height: 300 },
      { x: 400, y: 200 },
      root
    );
    var a = task(s.modeling, participant, 300, 180);
    var b = task(s.modeling, participant, 500, 180);

    return [ a, b ];
  }, 'LANE_MEMBER', function() {
    return null;
  });

  await expectRejected('data association touching fragment', function(s, f) {
    var dataObject = shape(s.modeling, f.root, 'bpmn:DataObjectReference', 240, 320);

    s.modeling.connect(dataObject, f.a);

    return [ f.a, f.b ];
  }, 'NON_SEQUENCE_FLOW', basicFragment);

  await expectRejected('disconnected member', function(s, f) {
    var lonely = task(s.modeling, f.root, 500, 360);

    return [ f.a, f.b, lonely ];
  }, 'NOT_REACHABLE_FROM_ENTRY', basicFragment);

  await expectRejected('unsupported gateway type', function(s) {
    var root = s.canvas.getRootElement();
    var start = s.reg.getAll().find(function(e) {
      return e.type === 'bpmn:StartEvent';
    });
    var ig = shape(s.modeling, root, 'bpmn:InclusiveGateway', 320, 200);
    var t = task(s.modeling, root, 500, 180);

    s.modeling.connect(start, ig);
    s.modeling.connect(ig, t);

    return [ ig, t ];
  }, 'UNSUPPORTED_ELEMENT_TYPE', function() {
    return null;
  });

  await expectRejected('two outgoing flows', function(s, f) {
    var secondEnd = endEvent(s.modeling, f.root, 680, 320);

    s.modeling.connect(f.b, secondEnd);

    return [ f.a, f.b ];
  }, 'INVALID_BOUNDARIES', basicFragment);

  // (5) object identity across the refactor ////////////////////////////////

  {
    var modeler = await createModeler(api);
    var s = services(modeler);
    var f = basicFragment(s);

    var memberBo = f.a.businessObject;
    var flowBo = f.a.outgoing[0].businessObject;
    var inboundBo = f.a.incoming[0].businessObject;

    var subProcess = s.extract.extract([ f.a, f.b ]);

    check(f.a.businessObject === memberBo, 'member business object is the same object');
    check(f.a.outgoing[0].businessObject === flowBo, 'internal flow business object is the same object');
    check(f.a.incoming.some(function(c) {
      return c.businessObject === inboundBo;
    }), 'external inbound business object retained');
    check(subProcess.businessObject.flowElements.indexOf(memberBo) !== -1, 'same BO instance in new containment');
    check(subProcess.businessObject.flowElements.indexOf(flowBo) !== -1, 'same flow BO instance in new containment');

    modeler.destroy();
  }

  // (6) full XML round trip through a fresh modeler ////////////////////////

  {
    var modeler = await createModeler(api);
    var s = services(modeler);
    var root = s.canvas.getRootElement();
    var start = s.reg.getAll().find(function(e) {
      return e.type === 'bpmn:StartEvent';
    });

    var gw = gateway(s.modeling, root, 320, 200);
    var t1 = task(s.modeling, root, 480, 120);
    var t2 = task(s.modeling, root, 480, 280);
    var end = endEvent(s.modeling, root, 700, 200);

    var inbound = s.modeling.connect(start, gw);
    var c1Flow = s.modeling.connect(gw, t1);
    s.modeling.connect(gw, t2);
    s.modeling.connect(t1, t2);
    var outbound = s.modeling.connect(t2, end);

    condition(s.modeling, s.moddle, c1Flow, '${a}');
    var cExit = condition(s.modeling, s.moddle, outbound, '${b}');
    setDefault(s.modeling, gw, gw.outgoing[1]);

    var subProcess = s.extract.extract([ gw, t1, t2 ]);

    var savedXml = await xml(modeler);

    check(savedXml.indexOf('subProcess') !== -1, 'XML contains sub process');
    check(savedXml.indexOf(inbound.id) !== -1 && savedXml.indexOf(outbound.id) !== -1, 'external flow ids preserved in XML');

    var reloaded = new api.BpmnJS({ container: document.createElement('div') });

    await reloaded.importXML(savedXml);

    var r = services(reloaded);
    var sp = r.reg.get(subProcess.id);

    check(sp && sp.type === 'bpmn:SubProcess', 'sub process reloaded');
    check(sp.businessObject.$parent && sp.businessObject.$parent.id === root.businessObject.id, 'reloaded sub process stays in the Process');

    var spFlowIds = sp.businessObject.flowElements.map(function(fe) {
      return fe.id;
    });

    [ gw.id, t1.id, t2.id, c1Flow.id ].forEach(function(id) {
      check(spFlowIds.indexOf(id) !== -1, 'reloaded containment contains ' + id);
    });

    check(spFlowIds.length >= 7, 'sub process holds members, internal flows, events and bridges');

    var reloadedInbound = r.reg.get(inbound.id);
    var reloadedOutbound = r.reg.get(outbound.id);

    check(reloadedInbound.target === sp, 'reloaded inbound targets sub process');
    check(reloadedOutbound.source === sp, 'reloaded outbound sources from sub process');

    var innerEnd = sp.children.filter(function(e) {
      return e.type === 'bpmn:EndEvent';
    })[0];
    var bridgeOut = innerEnd.incoming[0];

    check(bridgeOut.businessObject.conditionExpression &&
          bridgeOut.businessObject.conditionExpression.body === cExit.body, 'reloaded condition lives on internal bridge');
    check(!reloadedOutbound.businessObject.conditionExpression, 'reloaded external flow unconditional');

    var reloadedGateway = r.reg.get(gw.id);

    check(reloadedGateway.businessObject.default, 'reloaded gateway still has an internal default');
    check(spFlowIds.indexOf(reloadedGateway.businessObject.default.id) !== -1, 'reloaded default flow lives inside the sub process');

    var startEvent = sp.children.filter(function(e) {
      return e.type === 'bpmn:StartEvent';
    })[0];

    check(startEvent && startEvent.outgoing.length === 1, 'reloaded plain start event with bridge');
    check(innerEnd.incoming.length === 1, 'reloaded plain end event with bridge');

    reloaded.destroy();
    modeler.destroy();
  }

  // (7) multi selection context pad entry //////////////////////////////////

  {
    var modeler = await createModeler(api);
    var s = services(modeler);
    var f = basicFragment(s);

    s.selection.select([ f.a, f.b ]);

    var entries = s.contextPad.getEntries([ f.a, f.b ]);

    check(!!entries['extract-sub-process'], 'context pad offers extract entry');
    check(entries['extract-sub-process'].title === '抽取子流程', 'context pad entry title');

    entries['extract-sub-process'].action.click({}, [ f.a, f.b ]);

    var subProcess = s.selection.get()[0];

    check(subProcess && subProcess.type === 'bpmn:SubProcess', 'pad click extracts and selects the sub process');
    check(f.a.businessObject.$parent === subProcess.businessObject, 'pad click performed the real refactor');

    s.stack.undo();

    check(!s.reg.get(subProcess.id), 'undo after pad click removes the frame');
    check(f.a.businessObject.$parent === f.root.businessObject, 'undo after pad click restores containment');

    // single selection must not show the entry
    s.selection.select([ f.a ]);

    var singleEntries = s.contextPad.getEntries(f.a);

    check(!singleEntries['extract-sub-process'], 'no extract entry for single element pad');

    modeler.destroy();
  }

  // (8) validation error through the pad does not break the modeler /////////

  {
    var modeler = await createModeler(api);
    var s = services(modeler);
    var f = basicFragment(s);
    var beforeXml = await xml(modeler);

    s.selection.select([ f.a ]);

    var entries = s.contextPad.getEntries([ f.a, f.b ]);

    // craft an invalid selection while invoking the pad action directly
    var badEntries = s.contextPad.getEntries([ f.a ]);

    check(!badEntries['extract-sub-process'], 'pad hides action when selection is too small');

    var threw = null;

    try {
      s.extract.extract([]);
    } catch (error) {
      threw = error;
    }

    check(threw && threw.reason === 'EMPTY_SELECTION', 'service rejects empty selection');
    check((await xml(modeler)) === beforeXml, 'failed extraction keeps XML intact');
    check(entries['extract-sub-process'], 'existing pad entries still available');

    modeler.destroy();
  }
}

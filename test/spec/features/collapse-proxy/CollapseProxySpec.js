import { expect } from 'chai';

import {
  bootstrapDiagram,
  inject
} from 'test/TestHelper';

import modelingModule from 'lib/features/modeling';
import interactionEventsModule from 'lib/features/interaction-events';
import outlineModule from 'lib/features/outline';

import {
  query as domQuery
} from 'min-dom';

import {
  attr as svgAttr
} from 'tiny-svg';


describe('features/collapse-proxy', function() {

  beforeEach(bootstrapDiagram({
    modules: [
      modelingModule,
      interactionEventsModule,
      outlineModule
    ]
  }));


  // nested groups:
  //
  // outer (collapsible)
  //   inner (collapsible)
  //     a
  //     a2
  // b (outside)
  // g2 (collapsible)
  //   c
  var rootShape,
      outer, inner, g2,
      a, a2, b, c,
      external, internal, between, label;

  beforeEach(inject(function(elementFactory, canvas) {

    rootShape = elementFactory.createRoot({ id: 'root' });

    canvas.setRootElement(rootShape);

    outer = elementFactory.createShape({
      id: 'outer',
      x: 100, y: 100, width: 300, height: 300
    });
    canvas.addShape(outer, rootShape);

    inner = elementFactory.createShape({
      id: 'inner',
      x: 120, y: 120, width: 200, height: 200
    });
    canvas.addShape(inner, outer);

    a = elementFactory.createShape({
      id: 'a',
      x: 150, y: 150, width: 50, height: 50
    });
    canvas.addShape(a, inner);

    a2 = elementFactory.createShape({
      id: 'a2',
      x: 220, y: 220, width: 40, height: 40
    });
    canvas.addShape(a2, inner);

    b = elementFactory.createShape({
      id: 'b',
      x: 500, y: 150, width: 50, height: 50
    });
    canvas.addShape(b, rootShape);

    g2 = elementFactory.createShape({
      id: 'g2',
      x: 500, y: 300, width: 200, height: 200
    });
    canvas.addShape(g2, rootShape);

    c = elementFactory.createShape({
      id: 'c',
      x: 540, y: 340, width: 50, height: 50
    });
    canvas.addShape(c, g2);

    // external connection a -> b, parented on the root like real cross-group edges
    external = elementFactory.createConnection({
      id: 'external',
      source: a,
      target: b,
      waypoints: [
        { x: 175, y: 175 },
        { x: 400, y: 175 },
        { x: 525, y: 175 }
      ]
    });
    canvas.addConnection(external, rootShape);

    // internal connection, fully contained in inner/outer
    internal = elementFactory.createConnection({
      id: 'internal',
      source: a,
      target: a2,
      waypoints: [
        { x: 200, y: 175 },
        { x: 240, y: 240 }
      ]
    });
    canvas.addConnection(internal, outer);

    // connection between the two groups
    between = elementFactory.createConnection({
      id: 'between',
      source: a,
      target: c,
      waypoints: [
        { x: 175, y: 175 },
        { x: 565, y: 365 }
      ]
    });
    canvas.addConnection(between, rootShape);

    label = elementFactory.createLabel({
      id: 'internalLabel',
      x: 210, y: 200, width: 60, height: 20,
      labelTarget: internal
    });
    canvas.addShape(label, outer);
  }));


  describe('display', function() {

    it('should leave connections untouched while groups are expanded',
      inject(function(collapseProxy) {

        // when
        var display = collapseProxy.getDisplay(external);

        // then
        expect(display).to.equal(null);
        expect(collapseProxy.isDisplayed(external)).to.equal(true);
        expect(collapseProxy.getWaypoints(external)).to.equal(external.waypoints);
      })
    );


    it('should project external connection onto collapsed boundary',
      inject(function(modeling, collapseProxy, elementRegistry) {

        // given
        modeling.toggleCollapse(outer);

        // when
        var display = collapseProxy.getDisplay(external);

        // then it ends on the group boundary, the real endpoint is unchanged
        expect(display.hidden).to.equal(false);
        expect(display.source).to.equal(outer);
        expect(display.target).to.equal(null);
        expect(display.waypoints[0]).to.eql({ x: 400, y: 175 });

        expect(external.source).to.equal(a);
        expect(external.target).to.equal(b);
        expect(external.waypoints[0]).to.eql({ x: 175, y: 175 });

        expect(svgAttr(elementRegistry.getGraphics(external), 'display'))
          .to.equal('block');
      })
    );


    it('should hide connection with both ends in the same collapsed group',
      inject(function(modeling, collapseProxy, elementRegistry) {

        // when
        modeling.toggleCollapse(outer);

        // then
        expect(collapseProxy.getDisplay(internal).hidden).to.equal(true);
        expect(collapseProxy.isDisplayed(internal)).to.equal(false);
        expect(svgAttr(elementRegistry.getGraphics(internal), 'display'))
          .to.equal('none');

        // business relationship is untouched
        expect(internal.source).to.equal(a);
        expect(internal.target).to.equal(a2);
      })
    );


    it('should hide the external label together with its connection',
      inject(function(modeling, elementRegistry) {

        // when
        modeling.toggleCollapse(outer);

        // then
        expect(svgAttr(elementRegistry.getGraphics(label), 'display'))
          .to.equal('none');
      })
    );


    it('should project a connection between two groups onto both boundaries',
      inject(function(modeling, collapseProxy) {

        // given
        modeling.toggleCollapse(outer);

        // assume only one side is proxied while g2 is expanded
        expect(collapseProxy.getDisplay(between).target).to.equal(null);

        // when
        modeling.toggleCollapse(g2);

        // then
        var display = collapseProxy.getDisplay(between);

        expect(display.hidden).to.equal(false);
        expect(display.source).to.equal(outer);
        expect(display.target).to.equal(g2);
        expect(display.waypoints[0].x).to.equal(400);
        expect(between.source).to.equal(a);
        expect(between.target).to.equal(c);
      })
    );


    it('should land nested collapse on the outermost visible ancestor',
      inject(function(modeling, collapseProxy) {

        // given outer collapsed, then inner collapsed independently
        modeling.toggleCollapse(inner);
        modeling.toggleCollapse(outer);

        // assume inner is the only visible collapsed group while outer is open
        expect(collapseProxy.getCollapsedAncestor(a)).to.equal(inner);

        // when outer collapses again
        modeling.toggleCollapse(outer);

        // then the proxy lands on outer, not on the hidden inner group
        var display = collapseProxy.getDisplay(external);

        expect(display.source).to.equal(outer);
        expect(display.waypoints[0].x).to.equal(400);
      })
    );
  });


  describe('graphics, hit and markers', function() {

    it('should draw the proxy path instead of the real routing',
      inject(function(modeling, elementRegistry) {

        // given
        modeling.toggleCollapse(outer);

        // when
        var visual = getVisual(elementRegistry, external);

        // then
        expect(svgAttr(visual, 'd')).to.match(/^M400,175/);
      })
    );


    it('should update the hit area to the proxy geometry',
      inject(function(modeling, elementRegistry) {

        // given
        modeling.toggleCollapse(outer);

        // when
        var hit = getHit(elementRegistry, external);

        // then the hit starts at the boundary, not at the hidden anchor
        expect(svgAttr(hit, 'd')).to.match(/^M400,175/);
      })
    );


    it('should proxy a connection added while the group is already collapsed',
      inject(function(modeling, elementFactory, canvas, elementRegistry, collapseProxy) {

        // given the group is collapsed before the edge exists
        modeling.toggleCollapse(outer);

        // when a new external edge is added against the hidden node
        var later = elementFactory.createConnection({
          id: 'later',
          source: a,
          target: b,
          waypoints: [
            { x: 175, y: 250 },
            { x: 525, y: 250 }
          ]
        });

        canvas.addConnection(later, rootShape);

        // then it is proxied immediately, including its hit area
        expect(collapseProxy.getWaypoints(later)[0].x).to.equal(400);
        expect(svgAttr(elementRegistry.getGraphics(later), 'display'))
          .to.equal('block');
        expect(svgAttr(getHit(elementRegistry, later), 'd'))
          .to.match(/^M400,250/);
      })
    );


    it('should keep hover on the visible proxy connection',
      inject(function(modeling, eventBus, elementRegistry, canvas) {

        // given
        modeling.toggleCollapse(outer);

        var gfx = elementRegistry.getGraphics(external);

        // when
        eventBus.fire('element.hover', { element: external, gfx: gfx });

        // then the marker is on the real connection's graphics
        expect(canvas.hasMarker(external, 'hover')).to.equal(true);

        // and out removes it again
        eventBus.fire('element.out', { element: external, gfx: gfx });
        expect(canvas.hasMarker(external, 'hover')).to.equal(false);
      })
    );


    it('should keep selection on the visible proxy connection',
      inject(function(modeling, selection, canvas) {

        // given
        modeling.toggleCollapse(outer);

        // when
        selection.select(external);

        // then
        expect(selection.isSelected(external)).to.equal(true);
        expect(canvas.hasMarker(external, 'selected')).to.equal(true);
      })
    );


    it('should size the selection outline to the proxy geometry',
      inject(function(modeling, selection, elementRegistry) {

        // given
        modeling.toggleCollapse(outer);

        // when selecting to lazily create the outline
        selection.select(external);

        var outline = getOutline(elementRegistry, external);

        // then the outline starts at the proxy boundary, not the hidden anchor
        expect(parseFloat(svgAttr(outline, 'x'))).to.equal(400 - 5);
      })
    );
  });


  describe('rules', function() {

    it('should reject reconnect onto the collapsed group itself',
      inject(function(modeling, rules) {

        // given
        modeling.toggleCollapse(outer);

        // when
        var allowed = rules.allowed('connection.reconnect', {
          connection: external,
          source: outer,
          target: b
        });

        // then
        expect(allowed).to.equal(false);
      })
    );


    it('should reject connection.create from a collapsed group',
      inject(function(modeling, rules) {

        // given
        modeling.toggleCollapse(outer);

        // when / then
        expect(rules.allowed('connection.create', {
          source: outer,
          target: b
        })).to.equal(false);
      })
    );


    it('should allow reconnect to an explicit real node inside the group',
      inject(function(modeling, rules) {

        // given
        modeling.toggleCollapse(outer);

        // when / then
        expect(rules.allowed('connection.reconnect', {
          connection: external,
          source: a2,
          target: b
        })).to.equal(true);
      })
    );
  });


  describe('command stack', function() {

    it('should move collapsed group and undo collapse state and geometry',
      inject(function(modeling, commandStack, collapseProxy, elementRegistry) {

        // given
        modeling.toggleCollapse(outer);

        var beforeX = outer.x,
            beforeWaypoints = external.waypoints.map(copyPoint),
            beforeProxy = collapseProxy.getWaypoints(external).map(copyPoint);

        // when moving the collapsed group (children move along)
        modeling.moveElements([ outer ], { x: 50, y: 0 });

        // then the proxy follows the moved boundary, endpoints stay real
        expect(outer.x).to.equal(beforeX + 50);
        expect(external.source).to.equal(a);
        expect(collapseProxy.getWaypoints(external)[0].x)
          .to.equal(beforeProxy[0].x + 50);
        expect(external.waypoints[0].x).to.equal(beforeWaypoints[0].x + 50);

        // when undo
        commandStack.undo();

        // then collapse state, position and canonical geometry are restored
        expect(outer.x).to.equal(beforeX);
        expect(outer.collapsed).to.equal(true);
        expect(external.waypoints.map(copyPoint)).to.eql(beforeWaypoints);
        expect(collapseProxy.getWaypoints(external).map(copyPoint))
          .to.eql(beforeProxy);

        // redo re-applies the move
        commandStack.redo();
        expect(outer.x).to.equal(beforeX + 50);
      })
    );


    it('should reconnect to a real node and undo the real connection',
      inject(function(modeling, commandStack, collapseProxy, elementRegistry) {

        // given outer collapsed
        modeling.toggleCollapse(outer);

        var originalTarget = external.target,
            originalWaypoints = external.waypoints.slice();

        // when reconnecting explicitly to a2, never to the group
        modeling.reconnectEnd(external, a2, { x: 240, y: 240 });

        // then the explicit node is the real target
        expect(external.target).to.equal(a2);
        expect(external.target).to.equal(elementRegistry.get('a2'));

        // both ends are now inside the collapsed group -> hidden
        expect(collapseProxy.isDisplayed(external)).to.equal(false);
        expect(svgAttr(elementRegistry.getGraphics(external), 'display'))
          .to.equal('none');

        // when undo
        commandStack.undo();

        // then the real target, waypoints and visibility are restored
        expect(external.target).to.equal(originalTarget);
        expect(external.waypoints).to.eql(originalWaypoints);
        expect(external.source).to.equal(a);
        expect(collapseProxy.isDisplayed(external)).to.equal(true);
        expect(svgAttr(elementRegistry.getGraphics(external), 'display'))
          .to.equal('block');
      })
    );


    it('should undo collapsing both ends and restore the proxies in order',
      inject(function(modeling, commandStack, collapseProxy) {

        // given both groups collapsed, g2's toggle being the latest command
        modeling.toggleCollapse(outer);
        modeling.toggleCollapse(g2);
        modeling.toggleCollapse(g2);
        modeling.toggleCollapse(g2);

        expect(g2.collapsed).to.equal(true);

        var displayBefore = collapseProxy.getDisplay(between);

        expect(displayBefore.source).to.equal(outer);
        expect(displayBefore.target).to.equal(g2);

        // when undoing the g2 collapse
        commandStack.undo();

        // then the target proxy disappears while the real target is preserved
        expect(g2.collapsed).to.equal(false);
        expect(collapseProxy.getDisplay(between).target).to.equal(null);
        expect(between.target).to.equal(c);

        // redo collapses g2 again
        commandStack.redo();
        expect(g2.collapsed).to.equal(true);
        expect(collapseProxy.getDisplay(between).target).to.equal(g2);
      })
    );


    it('should delete an inner endpoint while collapsed and restore it on undo',
      inject(function(modeling, commandStack, collapseProxy, elementRegistry) {

        // given outer collapsed, external connection sourced at hidden a
        modeling.toggleCollapse(outer);

        expect(external.source).to.equal(a);

        // when deleting the hidden endpoint
        modeling.removeShape(a);

        // then its connections are removed, the group stays collapsed
        expect(elementRegistry.get('a')).to.equal(undefined);
        expect(elementRegistry.get('external')).to.equal(undefined);
        expect(outer.collapsed).to.equal(true);

        // when undoing the deletion
        commandStack.undo();

        // then the real connection and endpoint return, still proxied
        var restored = elementRegistry.get('external');

        expect(restored).to.exist;
        expect(restored.source).to.equal(elementRegistry.get('a'));
        expect(restored.target).to.equal(b);
        expect(outer.collapsed).to.equal(true);
        expect(collapseProxy.isDisplayed(restored)).to.equal(true);

        // when expanding again (including nested groups)
        modeling.toggleCollapse(outer);

        if (inner.collapsed) {
          modeling.toggleCollapse(inner);
        }

        // then the real endpoints and routing show without proxying
        expect(outer.collapsed).to.equal(false);
        expect(collapseProxy.getDisplay(restored)).to.equal(null);
        expect(restored.source).to.equal(elementRegistry.get('a'));
        expect(restored.target).to.equal(b);
      })
    );


    it('should restore everything across the full undo / redo chain',
      inject(function(modeling, commandStack, collapseProxy) {

        // given a history of collapse, move and reconnect
        modeling.toggleCollapse(outer);
        modeling.moveElements([ outer ], { x: 20, y: 0 });
        modeling.reconnectEnd(external, a2, { x: 240, y: 240 });

        // when undoing the complete stack
        while (commandStack.canUndo()) {
          commandStack.undo();
        }

        // then all groups are expanded and the original geometry is back
        expect(outer.collapsed).to.equal(false);
        expect(inner.collapsed).to.equal(false);
        expect(g2.collapsed).to.equal(false);
        expect(external.source).to.equal(a);
        expect(external.target).to.equal(b);
        expect(external.waypoints).to.eql([
          { x: 175, y: 175 },
          { x: 400, y: 175 },
          { x: 525, y: 175 }
        ]);
        expect(collapseProxy.getDisplay(external)).to.equal(null);

        // when redoing the complete chain
        while (commandStack.canRedo()) {
          commandStack.redo();
        }

        // then the model stays consistent, endpoints remain real nodes
        expect(external.source).to.equal(a);
        expect(external.target).to.equal(a2);
      })
    );
  });
});


// helpers //////////////////////

function getVisual(elementRegistry, element) {
  var gfx = elementRegistry.getGraphics(element);

  return gfx.querySelector('.djs-visual > *');
}

function getHit(elementRegistry, element) {
  var gfx = elementRegistry.getGraphics(element);

  return domQuery('.djs-hit', gfx);
}

function getOutline(elementRegistry, element) {
  var gfx = elementRegistry.getGraphics(element);

  return domQuery('.djs-outline', gfx);
}

function copyPoint(point) {
  return { x: point.x, y: point.y };
}

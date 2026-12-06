import { expect } from 'chai';

import {
  getBoundaryIntersection,
  getCollapsedAncestor,
  getConnectionDisplay
} from 'lib/features/collapse-proxy/CollapseProxyUtil';


describe('features/collapse-proxy - CollapseProxyUtil', function() {

  var rect = { x: 100, y: 100, width: 200, height: 200 };


  describe('getBoundaryIntersection', function() {

    it('should intersect the right edge on a horizontal ray', function() {

      // when
      var point = getBoundaryIntersection(rect, { x: 200, y: 200 }, { x: 600, y: 200 });

      // then
      expect(point).to.eql({ x: 300, y: 200 });
    });


    it('should intersect the left edge on a horizontal ray', function() {

      // when
      var point = getBoundaryIntersection(rect, { x: 200, y: 200 }, { x: 0, y: 200 });

      // then
      expect(point).to.eql({ x: 100, y: 200 });
    });


    it('should intersect the top edge on a vertical ray', function() {

      // when
      var point = getBoundaryIntersection(rect, { x: 200, y: 200 }, { x: 200, y: 0 });

      // then
      expect(point).to.eql({ x: 200, y: 100 });
    });


    it('should intersect the bottom edge on a diagonal ray', function() {

      // when
      var point = getBoundaryIntersection(rect, { x: 200, y: 200 }, { x: 200, y: 500 });

      // then
      expect(point.x).to.equal(200);
      expect(point.y).to.equal(300);
    });


    it('should always return a point for degenerate input', function() {

      // when the outside point equals the inside point
      var point = getBoundaryIntersection(rect, { x: 200, y: 200 }, { x: 200, y: 200 });

      // then a boundary/mid point is still returned
      expect(point).to.exist;
      expect(typeof point.x).to.equal('number');
      expect(typeof point.y).to.equal('number');
    });
  });


  describe('getCollapsedAncestor', function() {

    function node(id, attrs) {
      return Object.assign({ id, children: [] }, attrs || {});
    }


    it('should return null when no ancestor is collapsed', function() {

      // given
      var root = node('root'),
          group = node('group'),
          leaf = node('leaf');

      group.parent = root;
      leaf.parent = group;

      // when / then
      expect(getCollapsedAncestor(leaf)).to.equal(null);
    });


    it('should return the outermost collapsed ancestor', function() {

      // given outer and inner both collapsed
      var root = node('root'),
          outer = node('outer', { collapsed: true }),
          inner = node('inner', { collapsed: true }),
          leaf = node('leaf');

      outer.parent = root;
      inner.parent = outer;
      leaf.parent = inner;

      // when / then the outermost visible collapsed group wins
      expect(getCollapsedAncestor(leaf)).to.equal(outer);
    });


    it('should not hide a collapsed group by itself', function() {

      // given a collapsed group that is a visible endpoint
      var root = node('root'),
          group = node('group', { collapsed: true });

      group.parent = root;

      // when / then the group is visible, not proxied onto itself
      expect(getCollapsedAncestor(group)).to.equal(null);
    });


    it('should hide a collapsed group nested inside another collapsed group',
      function() {

        // given outer collapsed, inner collapsed and visible on its own
        var root = node('root'),
            outer = node('outer', { collapsed: true }),
            inner = node('inner', { collapsed: true });

        inner.parent = outer;
        outer.parent = root;

        // when / then inner is hidden by the outermost group
        expect(getCollapsedAncestor(inner)).to.equal(outer);
      }
    );


    it('should handle null', function() {
      expect(getCollapsedAncestor(null)).to.equal(null);
    });
  });


  describe('getConnectionDisplay', function() {

    function shape(id, bounds, attrs) {
      return Object.assign({ id, incoming: [], outgoing: [], labels: [] }, bounds, attrs || {});
    }

    function connection(id, source, target, waypoints) {
      return { id, source, target, waypoints, labels: [] };
    }


    it('should return null when neither end is collapsed', function() {

      // given
      var a = shape('a', { x: 0, y: 0, width: 10, height: 10 }),
          b = shape('b', { x: 100, y: 0, width: 10, height: 10 }),
          c = connection('c', a, b, [ { x: 10, y: 5 }, { x: 100, y: 5 } ]);

      // when / then
      expect(getConnectionDisplay(c)).to.equal(null);
    });


    it('should hide a connection fully inside one collapsed group', function() {

      // given
      var group = shape('group', { x: 0, y: 0, width: 100, height: 100 }, { collapsed: true }),
          a = shape('a', { x: 10, y: 10, width: 10, height: 10 }),
          b = shape('b', { x: 50, y: 50, width: 10, height: 10 });

      a.parent = group;
      b.parent = group;

      var c = connection('c', a, b, [ { x: 20, y: 20 }, { x: 55, y: 55 } ]);

      // when
      var display = getConnectionDisplay(c);

      // then
      expect(display.hidden).to.equal(true);
      expect(display.source).to.equal(group);
      expect(display.target).to.equal(group);
    });


    it('should project a crossing connection onto the group boundary', function() {

      // given
      var group = shape('group', { x: 100, y: 100, width: 200, height: 200 }, { collapsed: true }),
          a = shape('a', { x: 150, y: 150, width: 50, height: 50 }),
          b = shape('b', { x: 500, y: 150, width: 50, height: 50 });

      a.parent = group;

      var c = connection('c', a, b, [
        { x: 175, y: 175 },
        { x: 400, y: 175 },
        { x: 525, y: 175 }
      ]);

      // when
      var display = getConnectionDisplay(c);

      // then
      expect(display.hidden).to.equal(false);
      expect(display.source).to.equal(group);
      expect(display.target).to.equal(null);
      expect(display.waypoints[0]).to.eql({ x: 300, y: 175 });

      // canonical waypoints are untouched
      expect(c.waypoints[0]).to.eql({ x: 175, y: 175 });
    });


    it('should drop waypoints hidden inside the collapsed group', function() {

      // given
      var group = shape('group', { x: 100, y: 100, width: 200, height: 200 }, { collapsed: true }),
          a = shape('a', { x: 150, y: 150, width: 50, height: 50 }),
          b = shape('b', { x: 500, y: 300, width: 50, height: 50 });

      a.parent = group;

      var c = connection('c', a, b, [
        { x: 175, y: 175 },
        { x: 250, y: 250 },
        { x: 525, y: 325 }
      ]);

      // when
      var display = getConnectionDisplay(c);

      // then the inner bendpoint is gone and the path starts at the boundary
      expect(display.waypoints).to.have.length(2);
      expect(display.waypoints[0].x).to.equal(300);
      expect(display.waypoints[1]).to.eql({ x: 525, y: 325 });
    });
  });
});

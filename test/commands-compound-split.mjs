import { expect } from 'chai';
import cytoscape from '../src/test.mjs';

// Validation errors are identified by name/issues rather than `instanceof` so
// the same tests also work under TEST_BUILD, where cy comes from the bundled
// build. Layout epoch is asserted through the returned record for the same
// reason (the bundle and the raw source import are separate module instances).
const expectValidationError = err => {
  expect( err, 'expected a validation error to be thrown' ).to.not.equal( null );
  expect( err.name ).to.equal( 'CompoundSplitValidationError' );
  expect( Array.isArray( err.issues ) ).to.equal( true );
};

/**
 * Headless coverage for the compound-node split command
 * (`cy.splitCompound` / `src/commands/compound-split.mjs`):
 *
 *  - nested compound splitting (three levels, compound direct child)
 *  - screen-position preservation and order restoration
 *  - caller-supplied edge mapping, unmapped-edge and self-loop policies
 *  - validation-before-commit atomicity
 *  - execution while an async layout is running + stale late callbacks
 *  - conflict-aware undo when other edits intervene
 */

const delay = ms => new Promise( resolve => setTimeout( resolve, ms ) );

/* ---------------------------------------------------------------------------
 * A controllable async layout: recurring frames write positions, and it keeps
 * a cancelable delayed "structural writeback" callback that simulates a late
 * layout continuation holding pre-split element references.
 * ------------------------------------------------------------------------- */

let asyncLayoutRegistered = false;

function registerAsyncGuardLayout(){
  if( asyncLayoutRegistered ){ return; }
  asyncLayoutRegistered = true;

  function AsyncGuardLayout( options ){
    this.options = options;
    this.stopped = false;
    this.tickCount = 0;
    this.intervalId = null;
    this.lateTimerId = null;
  }

  AsyncGuardLayout.prototype.run = function(){
    const layout = this;
    const options = this.options;

    layout.stopped = false;
    layout.tickCount = 0;

    // Repeated async frames, like an animated force-directed layout.
    layout.intervalId = setInterval( () => {
      if( layout.stopped ){ return; }

      layout.tickCount++;

      options.eles.nodes().forEach( ( node, i ) => {
        if( !node.isParent() ){
          node.silentPosition( { x: 5000 + i * 10, y: 6000 + i * 10 } );
        }
      } );

      if( layout.tickCount >= 100 ){
        layout.stop();
      }
    }, 5 );

    // A late structural callback captured from the pre-split generation. The
    // test invokes `flushLateWriteback()` directly to model a continuation that
    // was already queued when stop() ran; the real timer is canceled by stop().
    layout.lateWriteback = function(){
      const refs = options.guardRefs || {};

      if( refs.shell ){
        // Stale callback tries to move the deleted shell ref and rewrite the
        // old parent relation through the detached element.
        refs.shell.position( { x: 99999, y: 99999 } );
        refs.shell.move( { parent: options.guardOldParentId } );
      }

      ( refs.children || [] ).forEach( child => {
        // Stale callback tries to put promoted children back under the shell id.
        child.move( { parent: options.guardShellId } );
      } );
    };

    layout.flushLateWriteback = function(){
      return layout.lateWriteback();
    };

    layout.lateTimerId = setTimeout( () => {
      if( !layout.stopped ){ layout.lateWriteback(); }
    }, 1000 );

    return this;
  };

  AsyncGuardLayout.prototype.stop = function(){
    this.stopped = true;

    if( this.intervalId != null ){
      clearInterval( this.intervalId );
      this.intervalId = null;
    }

    if( this.lateTimerId != null ){
      clearTimeout( this.lateTimerId );
      this.lateTimerId = null;
    }

    this.emit( 'layoutstop' );

    return this;
  };

  cytoscape.use( function( cs ){
    cs( 'layout', 'split-async-guard', AsyncGuardLayout );
  } );
}

/* ---------------------------------------------------------------------------
 * Canonical nested graph
 *
 * root (level 1)
 * └─ outer (level 2)
 *    ├─ sib (leaf sibling of the shell)
 *    └─ shell (level 3, the split target, initially selected)
 *       ├─ a (leaf)            at (220,180)
 *       ├─ b (leaf)            at (300,180)
 *       └─ sub (compound)      at (260,300)
 *          ├─ d1 (leaf)        at (230,300)
 *          └─ d2 (leaf)        at (290,300)
 *
 * Shell-incident edges:
 *   e-out: shell -> sib   (map shell endpoint to a)
 *   e-in : b -> shell     (map shell endpoint to a)
 *   e-sub: shell -> d1    (map shell endpoint to direct child sub)
 * e-ab (a -> b) does not touch the shell and must be untouched.
 * ------------------------------------------------------------------------- */

const GRAPH = {
  nodes: [
    { data: { id: 'root', label: 'Root' }, position: { x: 0, y: 0 } },
    { data: { id: 'outer', parent: 'root', label: 'Outer' }, position: { x: 120, y: 120 } },
    { data: { id: 'sib', parent: 'outer', label: 'Sibling' }, position: { x: 60, y: 60 } },
    { data: { id: 'shell', parent: 'outer', label: 'Shell', kind: 'group-shell' }, position: { x: 260, y: 220 }, selected: true },
    { data: { id: 'a', parent: 'shell', label: 'A' }, position: { x: 220, y: 180 } },
    { data: { id: 'b', parent: 'shell', label: 'B' }, position: { x: 300, y: 180 } },
    { data: { id: 'sub', parent: 'shell', label: 'SubGroup' }, position: { x: 260, y: 300 } },
    { data: { id: 'd1', parent: 'sub', label: 'D1' }, position: { x: 230, y: 300 } },
    { data: { id: 'd2', parent: 'sub', label: 'D2' }, position: { x: 290, y: 300 } }
  ],
  edges: [
    { data: { id: 'e-out', source: 'shell', target: 'sib' } },
    { data: { id: 'e-in', source: 'b', target: 'shell' } },
    { data: { id: 'e-sub', source: 'shell', target: 'd1' } },
    { data: { id: 'e-ab', source: 'a', target: 'b' } },
    { data: { id: 'e-loop', source: 'shell', target: 'shell' } }
  ]
};

// Default caller mapping for the canonical graph (all shell edges mapped).
function canonicalMapper( extra ){
  const table = Object.assign( {
    'e-out': 'a',
    'e-in': 'a',
    'e-sub': 'sub',
    'e-loop': { source: 'a', target: 'b' }
  }, extra || {} );

  return ( edge, info ) => {
    const mapped = table[ edge.id() ];

    if( typeof mapped === 'function' ){
      return mapped( edge, info );
    }

    return mapped;
  };
}

function createCy(){
  registerAsyncGuardLayout();

  const cy = cytoscape( { headless: true } );

  // Cytoscape keeps references to the passed data/position objects and mutates
  // parent fields during moves, so give every instance its own deep copy.
  cy.add( JSON.parse( JSON.stringify( GRAPH ) ) );

  return cy;
}

const posOf = ( cy, id ) => {
  const p = cy.getElementById( id ).position();

  return { x: p.x, y: p.y };
};

const ids = collection => collection.map( ele => ele.id() );

describe('Compound node split command', function(){
  let cy;

  beforeEach( function(){
    cy = createCy();
  } );

  afterEach( function(){
    if( cy && !cy.destroyed() ){
      cy.destroy();
    }
  } );

  describe('validation and atomicity', function(){
    it('rejects a missing target with a structured issue and changes nothing', function(){
      const before = {
        nodes: cy.nodes().length,
        edges: cy.edges().length,
        shellChildren: ids( cy.$( '#shell' ).children() ),
        outerChildren: ids( cy.$( '#outer' ).children() )
      };

      // No selection either (shell was selected via JSON, but clear it).
      cy.$( ':selected' ).unselect();

      let err = null;

      try {
        cy.splitCompound();
      } catch( e ){
        err = e;
      }

      expectValidationError( err );
      expect( err.issues.map( i => i.code ) ).to.include( 'NO_TARGET' );

      expect( cy.nodes().length ).to.equal( before.nodes );
      expect( cy.edges().length ).to.equal( before.edges );
      expect( ids( cy.$( '#shell' ).children() ) ).to.deep.equal( before.shellChildren );
      expect( ids( cy.$( '#outer' ).children() ) ).to.deep.equal( before.outerChildren );
      expect( cy.getElementById( 'shell' ).nonempty() ).to.equal( true );
    } );

    it('rejects a target that is not a compound parent', function(){
      let err = null;

      try {
        cy.splitCompound( 'a', { mapShellEdge: canonicalMapper() } );
      } catch( e ){
        err = e;
      }

      expectValidationError( err );
      expect( err.issues.map( i => i.code ) ).to.include( 'TARGET_NOT_COMPOUND' );
      expect( cy.getElementById( 'a' ).parent().length ).to.equal( 1 );
    } );

    it('rejects an unknown id target', function(){
      let err = null;

      try {
        cy.splitCompound( '#no-such-id' );
      } catch( e ){
        err = e;
      }

      expectValidationError( err );
      expect( err.issues.map( i => i.code ) ).to.include( 'TARGET_NOT_FOUND' );
    } );

    it('rejects unmapped shell edges under the default reject policy without mutating', function(){
      const edgeEndpoints = {
        'e-out': [ cy.$( '#e-out' ).source().id(), cy.$( '#e-out' ).target().id() ],
        'e-in': [ cy.$( '#e-in' ).source().id(), cy.$( '#e-in' ).target().id() ],
        'e-sub': [ cy.$( '#e-sub' ).source().id(), cy.$( '#e-sub' ).target().id() ],
        'e-loop': [ cy.$( '#e-loop' ).source().id(), cy.$( '#e-loop' ).target().id() ]
      };

      let err = null;

      try {
        // No mapper at all => every shell edge is unmapped.
        cy.splitCompound( 'shell' );
      } catch( e ){
        err = e;
      }

      expectValidationError( err );
      const codes = err.issues.map( i => i.code );

      expect( codes ).to.include( 'EDGE_UNMAPPED' );
      // The error lists every unmapped shell edge, not just the first.
      const unmappedIssues = err.issues.filter( i => i.code === 'EDGE_UNMAPPED' );

      expect( unmappedIssues.length ).to.equal( 4 );

      // Nothing was committed.
      expect( cy.getElementById( 'shell' ).nonempty() ).to.equal( true );
      expect( ids( cy.$( '#shell' ).children() ) ).to.deep.equal( [ 'a', 'b', 'sub' ] );

      Object.keys( edgeEndpoints ).forEach( id => {
        const edge = cy.getElementById( id );

        expect( [ edge.source().id(), edge.target().id() ] ).to.deep.equal( edgeEndpoints[ id ] );
      } );
    } );

    it('rejects a mapping target that is not a direct child (never picks the first child)', function(){
      // d1 is a grandchild (inside sub), not a direct child of shell.
      const badMapper = () => 'd1';

      let err = null;

      try {
        cy.splitCompound( 'shell', { mapShellEdge: badMapper } );
      } catch( e ){
        err = e;
      }

      expectValidationError( err );
      expect( err.issues.map( i => i.code ) ).to.include( 'MAPPER_NOT_DIRECT_CHILD' );
      expect( cy.getElementById( 'shell' ).nonempty() ).to.equal( true );
      expect( cy.getElementById( 'e-out' ).target().id() ).to.equal( 'sib' );
    } );

    it('validates the self-loop policy before committing', function(){
      // Map the shell target endpoint of e-in (b -> shell) onto its own source
      // `b`, so the redirected edge becomes b -> b.
      const loopMapper = canonicalMapper( { 'e-in': 'b' } );

      let err = null;

      try {
        cy.splitCompound( 'shell', { mapShellEdge: loopMapper, selfLoops: 'reject' } );
      } catch( e ){
        err = e;
      }

      expectValidationError( err );
      expect( err.issues.map( i => i.code ) ).to.include( 'SELF_LOOP_FORBIDDEN' );
      expect( cy.getElementById( 'shell' ).nonempty() ).to.equal( true );
      expect( cy.$( '#e-in' ).target().id() ).to.equal( 'shell' );
    } );

    it('supports selfLoops: allow and selfLoops: delete', function(){
      const loopMapper = canonicalMapper( { 'e-in': 'b' } );

      const cmd = cy.splitCompound( 'shell', { mapShellEdge: loopMapper, selfLoops: 'allow' } );

      expect( cmd.status ).to.equal( 'committed' );
      expect( cy.$( '#e-in' ).source().id() ).to.equal( 'b' );
      expect( cy.$( '#e-in' ).target().id() ).to.equal( 'b' );
      expect( cy.$( '#e-in' ).isLoop() ).to.equal( true );

      // Fresh graph for the delete policy.
      cy.destroy();
      cy = createCy();

      const deleteMapper = canonicalMapper( { 'e-in': 'b' } );
      const delCmd = cy.splitCompound( 'shell', { mapShellEdge: deleteMapper, selfLoops: 'delete' } );

      expect( cy.getElementById( 'e-in' ).empty() ).to.equal( true );
      const deleteOp = delCmd.edges.find( op => op.id === 'e-in' );

      expect( deleteOp.op ).to.equal( 'delete' );
      expect( deleteOp.reason ).to.equal( 'self-loop' );
      expect( deleteOp.snapshot.data.source ).to.equal( 'b' );
    } );

    it('deletes explicitly-unmapped edges under unmappedEdges: delete and records snapshots', function(){
      // Mapper only handles e-out; all other shell edges are unmapped.
      const partialMapper = edge => edge.id() === 'e-out' ? 'a' : null;
      const cmd = cy.splitCompound( 'shell', { mapShellEdge: partialMapper, unmappedEdges: 'delete' } );

      expect( cy.getElementById( 'e-out' ).nonempty() ).to.equal( true );
      expect( cy.$( '#e-out' ).source().id() ).to.equal( 'a' );

      [ 'e-in', 'e-sub', 'e-loop' ].forEach( id => {
        expect( cy.getElementById( id ).empty() ).to.equal( true );
      } );

      const deleted = cmd.edges.filter( op => op.op === 'delete' );

      expect( deleted.map( op => op.id ).sort() ).to.deep.equal( [ 'e-in', 'e-loop', 'e-sub' ] );
      deleted.forEach( op => {
        expect( op.reason ).to.equal( 'unmapped' );
        expect( op.snapshot.data.id ).to.equal( op.id );
      } );
    } );
  } );

  describe('nested split execution', function(){
    it('promotes direct children to the grandparent, removes the shell and keeps positions stable', function(){
      const initialOuterOrder = ids( cy.$( '#outer' ).children() );
      const initialShellOrder = ids( cy.$( '#shell' ).children() );
      const positionsBefore = {};

      [ 'a', 'b', 'sub', 'd1', 'd2', 'shell', 'outer' ].forEach( id => {
        positionsBefore[ id ] = posOf( cy, id );
      } );

      let eventRecord = null;
      cy.on( 'compoundsplit', ( evt, payload ) => {
        eventRecord = payload.record;
      } );

      const cmd = cy.splitCompound( 'shell', { mapShellEdge: canonicalMapper() } );

      // --- shell deleted -----------------------------------------------------
      expect( cy.getElementById( 'shell' ).empty() ).to.equal( true );
      expect( cy.nodes().length ).to.equal( 8 ); // 9 nodes - shell
      expect( eventRecord ).to.equal( cmd );

      // --- direct children promoted to outer; nested compound stays intact ----
      expect( cy.$( '#a' ).parent().id() ).to.equal( 'outer' );
      expect( cy.$( '#b' ).parent().id() ).to.equal( 'outer' );
      expect( cy.$( '#sub' ).parent().id() ).to.equal( 'outer' );
      expect( ids( cy.$( '#sub' ).children() ) ).to.deep.equal( [ 'd1', 'd2' ] );
      expect( cy.$( '#d1' ).parent().id() ).to.equal( 'sub' );
      expect( cy.$( '#d2' ).parent().id() ).to.equal( 'sub' );

      // Outer's children: original sibling order with shell removed, then the
      // promoted children in their recorded direct-child order.
      expect( ids( cy.$( '#outer' ).children() ) ).to.deep.equal( [ 'sib', 'a', 'b', 'sub' ] );
      expect( initialShellOrder ).to.deep.equal( [ 'a', 'b', 'sub' ] );

      // --- no visual jump: absolute model positions are unchanged ------------
      [ 'a', 'b', 'sub', 'd1', 'd2' ].forEach( id => {
        expect( posOf( cy, id ) ).to.deep.equal( positionsBefore[ id ] );
        expect( cy.$( '#' + id ).renderedPosition() ).to.deep.equal( positionsBefore[ id ] );
      } );

      // --- edge redirection --------------------------------------------------
      expect( [ cy.$( '#e-out' ).source().id(), cy.$( '#e-out' ).target().id() ] ).to.deep.equal( [ 'a', 'sib' ] );
      expect( [ cy.$( '#e-in' ).source().id(), cy.$( '#e-in' ).target().id() ] ).to.deep.equal( [ 'b', 'a' ] );
      expect( [ cy.$( '#e-sub' ).source().id(), cy.$( '#e-sub' ).target().id() ] ).to.deep.equal( [ 'sub', 'd1' ] );

      // Edge not connected to the shell is untouched.
      expect( [ cy.$( '#e-ab' ).source().id(), cy.$( '#e-ab' ).target().id() ] ).to.deep.equal( [ 'a', 'b' ] );

      // The shell self-loop was mapped to { source: a, target: b }.
      expect( [ cy.$( '#e-loop' ).source().id(), cy.$( '#e-loop' ).target().id() ] ).to.deep.equal( [ 'a', 'b' ] );
      expect( cy.edges().length ).to.equal( 5 ); // nothing deleted in the happy path

      // --- selection follows the promoted children by default ----------------
      expect( ids( cy.$( ':selected' ) ).sort() ).to.deep.equal( [ 'a', 'b', 'sub' ] );

      // --- record shape ------------------------------------------------------
      expect( cmd.type ).to.equal( 'compound-split' );
      expect( cmd.version ).to.equal( 1 );
      expect( cmd.shellId ).to.equal( 'shell' );
      expect( cmd.newParentId ).to.equal( 'outer' );
      expect( cmd.children.map( c => c.id ) ).to.deep.equal( [ 'a', 'b', 'sub' ] );
      expect( cmd.children[ 0 ].position ).to.deep.equal( positionsBefore.a );
      expect( cmd.shell.snapshot.data.kind ).to.equal( 'group-shell' );
      expect( cmd.selection.before ).to.include( 'shell' );
      expect( cmd.selection.after.sort() ).to.deep.equal( [ 'a', 'b', 'sub' ] );

      const redirectOps = cmd.edges.filter( op => op.op === 'redirect' );

      expect( redirectOps.map( op => op.id ).sort() ).to.deep.equal( [ 'e-in', 'e-loop', 'e-out', 'e-sub' ] );

      const eOutOp = redirectOps.find( op => op.id === 'e-out' );

      expect( [ eOutOp.oldSource, eOutOp.oldTarget ] ).to.deep.equal( [ 'shell', 'sib' ] );
      expect( [ eOutOp.newSource, eOutOp.newTarget ] ).to.deep.equal( [ 'a', 'sib' ] );

      // The record is JSON-safe (functions attached afterwards are ignored).
      const json = JSON.parse( JSON.stringify( cmd ) );

      expect( json.shellId ).to.equal( 'shell' );
      expect( json.edges.length ).to.equal( 4 );
      expect( typeof json.undo ).to.equal( 'undefined' );

      // Keep the initial order reference for the undo test via a second command?
      // (This test only checks execution; undo is covered below.)
      expect( initialOuterOrder ).to.deep.equal( [ 'sib', 'shell' ] );
    } );

    it('accepts the options-object form and resolves the selected parent by default', function(){
      cy.$( '#shell' ).select();
      expect( cy.$( ':selected' ).nodes( ':parent' ).length ).to.equal( 1 );

      const cmd = cy.splitCompound( { mapShellEdge: canonicalMapper() } );

      expect( cmd.shellId ).to.equal( 'shell' );
      expect( cy.getElementById( 'shell' ).empty() ).to.equal( true );
      expect( cy.$( '#a' ).parent().id() ).to.equal( 'outer' );
    } );

    it('honors selectAfter: none', function(){
      const cmd = cy.splitCompound( 'shell', { mapShellEdge: canonicalMapper(), selectAfter: 'none' } );

      expect( cmd.selection.after ).to.deep.equal( [] );
      expect( cy.$( ':selected' ).length ).to.equal( 0 );
    } );
  } );

  describe('undo and redo', function(){
    it('restores parent relations, edge endpoints, order, positions and selection', function(){
      const initialPoolOrder = cy.mutableElements().map( ele => ele.id() );
      const initialOuterOrder = ids( cy.$( '#outer' ).children() );
      const initialShellOrder = ids( cy.$( '#shell' ).children() );
      const positionsBefore = {};

      [ 'shell', 'a', 'b', 'sub', 'd1', 'd2' ].forEach( id => {
        positionsBefore[ id ] = posOf( cy, id );
      } );

      const cmd = cy.splitCompound( 'shell', { mapShellEdge: canonicalMapper() } );

      // Sanity: split really happened.
      expect( cy.getElementById( 'shell' ).empty() ).to.equal( true );

      let undoEvent = null;
      cy.on( 'compoundsplitundo', ( evt, payload ) => {
        undoEvent = payload;
      } );

      const result = cmd.undo();

      expect( result.conflicts ).to.deep.equal( [] );
      expect( undoEvent.record ).to.equal( cmd );

      // Shell restored with its custom data and position.
      const shell = cy.getElementById( 'shell' );

      expect( shell.nonempty() ).to.equal( true );
      expect( shell.data( 'kind' ) ).to.equal( 'group-shell' );
      expect( posOf( cy, 'shell' ) ).to.deep.equal( positionsBefore.shell );
      expect( shell.parent().id() ).to.equal( 'outer' );

      // Children back under the shell in the original order.
      expect( ids( cy.$( '#shell' ).children() ) ).to.deep.equal( initialShellOrder );
      [ 'a', 'b', 'sub' ].forEach( id => {
        expect( cy.$( '#' + id ).parent().id() ).to.equal( 'shell' );
        expect( posOf( cy, id ) ).to.deep.equal( positionsBefore[ id ] );
      } );

      // Nested compound internals survived.
      expect( ids( cy.$( '#sub' ).children() ) ).to.deep.equal( [ 'd1', 'd2' ] );
      expect( cy.$( '#d1' ).parent().id() ).to.equal( 'sub' );

      // Grandparent sibling order restored.
      expect( ids( cy.$( '#outer' ).children() ) ).to.deep.equal( initialOuterOrder );

      // Edge endpoints restored.
      expect( [ cy.$( '#e-out' ).source().id(), cy.$( '#e-out' ).target().id() ] ).to.deep.equal( [ 'shell', 'sib' ] );
      expect( [ cy.$( '#e-in' ).source().id(), cy.$( '#e-in' ).target().id() ] ).to.deep.equal( [ 'b', 'shell' ] );
      expect( [ cy.$( '#e-sub' ).source().id(), cy.$( '#e-sub' ).target().id() ] ).to.deep.equal( [ 'shell', 'd1' ] );
      expect( [ cy.$( '#e-loop' ).source().id(), cy.$( '#e-loop' ).target().id() ] ).to.deep.equal( [ 'shell', 'shell' ] );
      expect( [ cy.$( '#e-ab' ).source().id(), cy.$( '#e-ab' ).target().id() ] ).to.deep.equal( [ 'a', 'b' ] );

      // Selection restored to the pre-command snapshot (shell selected).
      expect( ids( cy.$( ':selected' ) ) ).to.deep.equal( [ 'shell' ] );

      // Global element order restored.
      expect( cy.mutableElements().map( ele => ele.id() ) ).to.deep.equal( initialPoolOrder );

      // Record reports undone.
      expect( cmd.status ).to.equal( 'undone' );
      expect( result.restored ).to.include( 'shell:shell' );
      expect( result.restored ).to.include( 'selection' );

      // Redo re-applies the split from the record.
      const redoResult = cmd.redo();

      expect( redoResult.conflicts ).to.deep.equal( [] );
      expect( cmd.status ).to.equal( 'committed' );
      expect( cy.getElementById( 'shell' ).empty() ).to.equal( true );
      expect( ids( cy.$( '#outer' ).children() ) ).to.deep.equal( [ 'sib', 'a', 'b', 'sub' ] );
      expect( [ cy.$( '#e-out' ).source().id(), cy.$( '#e-out' ).target().id() ] ).to.deep.equal( [ 'a', 'sib' ] );
    } );

    it('restores deleted edges on undo after unmapped-delete commit', function(){
      const partialMapper = edge => edge.id() === 'e-out' ? 'a' : null;
      const cmd = cy.splitCompound( 'shell', { mapShellEdge: partialMapper, unmappedEdges: 'delete' } );

      expect( cy.getElementById( 'e-in' ).empty() ).to.equal( true );

      const result = cmd.undo();

      expect( result.conflicts ).to.deep.equal( [] );
      [ 'e-in', 'e-sub', 'e-loop' ].forEach( id => {
        expect( cy.getElementById( id ).nonempty() ).to.equal( true );
      } );

      // Snapshots restored the original endpoints.
      expect( [ cy.$( '#e-in' ).source().id(), cy.$( '#e-in' ).target().id() ] ).to.deep.equal( [ 'b', 'shell' ] );
      expect( [ cy.$( '#e-loop' ).source().id(), cy.$( '#e-loop' ).target().id() ] ).to.deep.equal( [ 'shell', 'shell' ] );

      // And the shell/children hierarchy is back.
      expect( cy.getElementById( 'shell' ).nonempty() ).to.equal( true );
      expect( ids( cy.$( '#shell' ).children() ) ).to.deep.equal( [ 'a', 'b', 'sub' ] );
    } );
  } );

  describe('conflict-aware undo', function(){
    it('restores unaffected objects and reports (never overwrites) concurrent edits', function(){
      const cmd = cy.splitCompound( 'shell', { mapShellEdge: canonicalMapper() } );

      // --- Concurrent edits after the command committed ----------------------
      // 1) Reparent promoted child b to the root (another editor operation).
      cy.$( '#b' ).move( { parent: 'root' } );

      // 2) Move child a (position edit).
      cy.$( '#a' ).position( { x: 9999, y: 9999 } );

      // 3) Reconnect redirected edge e-out to different endpoints.
      cy.$( '#e-out' ).move( { source: 'b', target: 'sib' } );

      // 4) Delete redirected edge e-sub.
      cy.$( '#e-sub' ).remove();

      const result = cmd.undo();
      const codes = result.conflicts.map( c => c.code );

      expect( codes ).to.include( 'CHILD_PARENT_CHANGED' );
      expect( codes ).to.include( 'CHILD_POSITION_CHANGED' );
      expect( codes ).to.include( 'EDGE_ENDPOINTS_CHANGED' );
      expect( codes ).to.include( 'EDGE_MISSING' );

      // Shell (untouched by concurrent edits) is restored.
      expect( cy.getElementById( 'shell' ).nonempty() ).to.equal( true );
      expect( cy.$( '#shell' ).parent().id() ).to.equal( 'outer' );

      // b: the concurrent reparent is preserved; undo does not force it back.
      expect( cy.$( '#b' ).parent().id() ).to.equal( 'root' );

      // a: parent relation was still at the committed state -> restored to shell,
      // but the concurrent position edit is preserved.
      expect( cy.$( '#a' ).parent().id() ).to.equal( 'shell' );
      expect( posOf( cy, 'a' ) ).to.deep.equal( { x: 9999, y: 9999 } );

      // sub: no conflict -> fully restored under the shell.
      expect( cy.$( '#sub' ).parent().id() ).to.equal( 'shell' );
      expect( posOf( cy, 'sub' ) ).to.deep.equal( { x: 260, y: 300 } );

      // e-out: concurrent endpoint change preserved.
      expect( [ cy.$( '#e-out' ).source().id(), cy.$( '#e-out' ).target().id() ] ).to.deep.equal( [ 'b', 'sib' ] );

      // e-sub stays deleted.
      expect( cy.getElementById( 'e-sub' ).empty() ).to.equal( true );

      // e-in was not touched concurrently -> restored to its original endpoints.
      expect( [ cy.$( '#e-in' ).source().id(), cy.$( '#e-in' ).target().id() ] ).to.deep.equal( [ 'b', 'shell' ] );

      // e-loop (mapped a->b) was not touched -> restored to shell self-loop.
      expect( [ cy.$( '#e-loop' ).source().id(), cy.$( '#e-loop' ).target().id() ] ).to.deep.equal( [ 'shell', 'shell' ] );

      // The record carries the conflict report for editor UI.
      expect( cmd.status ).to.equal( 'undone-with-conflicts' );
      expect( cmd.lastUndo.conflicts.length ).to.equal( result.conflicts.length );
    } );

    it('does not overwrite a shell id that another edit re-added', function(){
      const cmd = cy.splitCompound( 'shell', { mapShellEdge: canonicalMapper() } );

      // Another edit re-creates the shell id with different content.
      cy.add( {
        group: 'nodes',
        data: { id: 'shell', parent: 'outer', note: 'foreign shell' },
        position: { x: 777, y: 777 }
      } );

      const result = cmd.undo();
      const codes = result.conflicts.map( c => c.code );

      expect( codes ).to.include( 'SHELL_EXISTS' );

      // The foreign shell is untouched (data and position preserved).
      const foreign = cy.$( '#shell' );

      expect( foreign.data( 'note' ) ).to.equal( 'foreign shell' );
      expect( posOf( cy, 'shell' ) ).to.deep.equal( { x: 777, y: 777 } );

      // Children are not attached to the foreign shell; they stay promoted.
      expect( cy.$( '#a' ).parent().id() ).to.equal( 'outer' );
      expect( cy.$( '#b' ).parent().id() ).to.equal( 'outer' );
      expect( cy.$( '#sub' ).parent().id() ).to.equal( 'outer' );
      expect( ids( cy.$( '#shell' ).children() ) ).to.deep.equal( [] );
    } );

    it('reports a missing former parent instead of crashing', function(){
      const cmd = cy.splitCompound( 'shell', { mapShellEdge: canonicalMapper() } );

      // Remove outer (its removal cascades to sib and... shell is already gone;
      // a/b/sub were promoted to outer, so removing outer cascades them too).
      cy.$( '#outer' ).remove();

      // Rebuild the promoted children scenario is gone; just ensure undo reports
      // conflicts and does not throw.
      let result = null;

      expect( () => {
        result = cmd.undo();
      } ).to.not.throw();

      const codes = result.conflicts.map( c => c.code );

      expect( codes ).to.include( 'ANCESTOR_MISSING' );
      expect( codes ).to.include( 'CHILD_MISSING' );
    } );
  } );

  describe('layout concurrency', function(){
    it('runs during an active async layout, stops it and neutralizes stale writebacks', async function(){
      const layout = cy.layout( {
        name: 'split-async-guard',
        eles: cy.elements(),
        guardShellId: 'shell',
        guardOldParentId: 'outer',
        guardRefs: {
          shell: cy.getElementById( 'shell' )[ 0 ],
          children: [
            cy.getElementById( 'a' )[ 0 ],
            cy.getElementById( 'b' )[ 0 ],
            cy.getElementById( 'sub' )[ 0 ]
          ]
        }
      } );

      layout.run();

      // Let several async frames run so the layout has moved the nodes.
      await delay( 25 );

      expect( layout.tickCount ).to.be.greaterThan( 0 );
      expect( layout.stopped ).to.equal( false );

      // Positions immediately before the command (the on-screen state the split
      // must preserve). Capture and commit are synchronous w.r.t. timers.
      const positionsAtSplit = {};

      [ 'a', 'b', 'sub', 'd1', 'd2' ].forEach( id => {
        positionsAtSplit[ id ] = posOf( cy, id );
      } );

      const cmd = cy.splitCompound( 'shell', { mapShellEdge: canonicalMapper() } );

      // The command terminated the tracked layout.
      expect( layout.stopped ).to.equal( true );
      expect( layout.intervalId ).to.equal( null );
      expect( cmd.layout.stoppedCount ).to.be.greaterThan( 0 );
      expect( cmd.layout.epoch ).to.be.greaterThan( 0 );

      // The recurring frame counter is frozen at the split (interval cleared).
      const ticksAtSplit = layout.tickCount;

      // Simulate a late callback from the old layout generation that was already
      // in flight: it tries to move/restore the deleted shell and old parents.
      layout.flushLateWriteback();

      // Structural invariants after the stale writeback attempt.
      expect( cy.getElementById( 'shell' ).empty() ).to.equal( true );
      expect( cy.$( '#a' ).parent().id() ).to.equal( 'outer' );
      expect( cy.$( '#b' ).parent().id() ).to.equal( 'outer' );
      expect( cy.$( '#sub' ).parent().id() ).to.equal( 'outer' );
      expect( ids( cy.$( '#outer' ).children() ) ).to.deep.equal( [ 'sib', 'a', 'b', 'sub' ] );

      // The detached shell ref was not re-linked into outer's children.
      expect( cy.$( '#outer' ).children().map( ele => ele.id() ) ).to.not.include( 'shell' );

      // Child positions were not rewritten by the stale structural callback.
      [ 'a', 'b', 'sub', 'd1', 'd2' ].forEach( id => {
        expect( posOf( cy, id ) ).to.deep.equal( positionsAtSplit[ id ] );
      } );

      // Wait well past the layout's recurring interval and its delayed timer;
      // stop() cleared both, so no further writes may land.
      await delay( 80 );

      expect( layout.tickCount ).to.equal( ticksAtSplit );

      await delay( 40 );

      expect( layout.tickCount ).to.equal( ticksAtSplit );

      [ 'a', 'b', 'sub' ].forEach( id => {
        expect( posOf( cy, id ) ).to.deep.equal( positionsAtSplit[ id ] );
      } );

      // Edges were still redirected correctly despite the layout activity.
      expect( [ cy.$( '#e-out' ).source().id(), cy.$( '#e-out' ).target().id() ] ).to.deep.equal( [ 'a', 'sib' ] );
    } );

    it('does not require stopping layouts when stopLayouts is false', function(){
      const layout = cy.layout( {
        name: 'split-async-guard',
        eles: cy.elements(),
        guardShellId: 'shell',
        guardOldParentId: 'outer',
        guardRefs: { shell: cy.getElementById( 'shell' )[ 0 ], children: [] }
      } );

      layout.run();

      const cmd = cy.splitCompound( 'shell', {
        mapShellEdge: canonicalMapper(),
        stopLayouts: false
      } );

      expect( cmd.status ).to.equal( 'committed' );
      expect( cmd.layout.stoppedCount ).to.equal( 0 );
      // The caller owns the layout lifecycle when opting out.
      expect( layout.stopped ).to.equal( false );
      layout.stop();
    } );
  } );
});

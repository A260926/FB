/*
 * Operable example for the compound-node split command:
 *   cy.splitCompound(target, { mapShellEdge, unmappedEdges, selfLoops, ... })
 *
 * Served by the repo's debug static server (or opened directly after
 * `npm run build:umd`). The page loads ../build/cytoscape.umd.js, which bundles
 * src/commands/compound-split.mjs through the core API mixin.
 */
(function(){
  'use strict';

  var $ = function( id ){ return document.getElementById( id ); };

  var cy = null;
  var history = [];   // committed split records (each has undo()/redo())
  var future = [];     // undone records available for redo
  var layoutHandle = null;
  var layoutRunning = false;

  // ---------------------------------------------------------------------------
  // Nested grouping graph. Every edge incident to the demo shell `alpha` carries
  // `splitTo`: the id of the DIRECT child that should take over the shell
  // endpoint. This is the caller-supplied mapping contract exercised by the
  // command's mapShellEdge callback.
  // ---------------------------------------------------------------------------
  function buildElements(){
    return {
      nodes: [
        { data: { id: 'company', label: 'company' }, position: { x: 600, y: 420 } },
        { data: { id: 'dept', parent: 'company', label: 'department' }, position: { x: 600, y: 430 } },

        { data: { id: 'team-beta', parent: 'dept', label: 'team-beta' }, position: { x: 930, y: 250 } },
        { data: { id: 'beta-1', parent: 'team-beta', label: 'beta-1' }, position: { x: 870, y: 250 } },
        { data: { id: 'beta-2', parent: 'team-beta', label: 'beta-2' }, position: { x: 990, y: 250 } },

        // The split target shell (three levels deep: company > dept > alpha).
        { data: { id: 'alpha', parent: 'dept', label: 'team-alpha（拆分目标）' }, classes: 'shell', position: { x: 330, y: 360 } },
        { data: { id: 'lead', parent: 'alpha', label: 'lead' }, position: { x: 250, y: 250 } },

        { data: { id: 'pod-design', parent: 'alpha', label: 'pod-design' }, classes: 'pod', position: { x: 200, y: 470 } },
        { data: { id: 'design-1', parent: 'pod-design', label: 'design-1' }, position: { x: 140, y: 470 } },
        { data: { id: 'design-2', parent: 'pod-design', label: 'design-2' }, position: { x: 260, y: 470 } },

        { data: { id: 'pod-dev', parent: 'alpha', label: 'pod-dev' }, classes: 'pod', position: { x: 470, y: 470 } },
        { data: { id: 'dev-1', parent: 'pod-dev', label: 'dev-1' }, position: { x: 410, y: 470 } },
        { data: { id: 'dev-2', parent: 'pod-dev', label: 'dev-2' }, position: { x: 530, y: 470 } }
      ],
      edges: [
        // alpha -> beta-1 : map the shell source onto the `lead` child.
        { data: { id: 'ea1', source: 'alpha', target: 'beta-1', splitTo: 'lead' } },
        // beta-2 -> alpha : map the shell target onto the `pod-dev` child.
        { data: { id: 'ea2', source: 'beta-2', target: 'alpha', splitTo: 'pod-dev' } },
        // alpha -> design-1 (grandchild) : map onto the direct child pod-design.
        { data: { id: 'ea3', source: 'alpha', target: 'design-1', splitTo: 'pod-design' } },
        // Shell self-loop : a single child maps both endpoints -> a lead loop.
        { data: { id: 'ea4', source: 'alpha', target: 'alpha', splitTo: 'lead' } },
        // Edge on `dept` for the second-level nested split (maps to team-beta).
        { data: { id: 'ed1', source: 'dept', target: 'company', splitTo: 'team-beta' } },
        // Internal edges not touching any shell.
        { data: { id: 'e-d12', source: 'design-1', target: 'design-2' } },
        { data: { id: 'e-v12', source: 'dev-1', target: 'dev-2' } },
        { data: { id: 'e-b12', source: 'beta-1', target: 'beta-2' } }
      ]
    };
  }

  var STYLESHEET = [
    { selector: 'node', style: {
      'background-color': '#ffffff',
      'border-color': '#475569',
      'border-width': 1.5,
      'label': 'data(label)',
      'font-size': 12,
      'color': '#0f172a',
      'text-valign': 'center',
      'text-halign': 'center',
      'width': 42,
      'height': 30,
      'shape': 'round-rectangle'
    } },
    { selector: 'node:parent', style: {
      'background-color': 'rgba(99, 102, 241, 0.10)',
      'border-color': '#6366f1',
      'border-width': 2,
      'label': 'data(label)',
      'text-valign': 'top',
      'text-halign': 'center',
      'text-margin-y': 6,
      'font-weight': 700,
      'padding': 16,
      'width': 'label',
      'height': 'label'
    } },
    { selector: 'node.pod', style: {
      'background-color': 'rgba(14, 165, 233, 0.10)',
      'border-color': '#0284c7'
    } },
    { selector: 'node.shell', style: {
      'background-color': 'rgba(245, 158, 11, 0.16)',
      'border-color': '#f59e0b',
      'border-width': 3,
      'border-style': 'dashed'
    } },
    { selector: 'node:selected', style: {
      'border-color': '#dc2626',
      'border-width': 3,
      'overlay-color': '#dc2626',
      'overlay-opacity': 0.12,
      'overlay-padding': 6
    } },
    { selector: 'edge', style: {
      'width': 2,
      'line-color': '#94a3b8',
      'target-arrow-color': '#94a3b8',
      'target-arrow-shape': 'triangle',
      'curve-style': 'bezier',
      'font-size': 10
    } },
    { selector: 'edge:selected', style: {
      'line-color': '#dc2626',
      'target-arrow-color': '#dc2626',
      'width': 3
    } }
  ];

  // ---------------------------------------------------------------------------
  // Logging / UI state
  // ---------------------------------------------------------------------------
  function log( message, kind ){
    var box = $( 'log' );
    var line = document.createElement( 'div' );
    line.className = 'log-line ' + ( kind || 'info' );
    var time = new Date().toLocaleTimeString();
    line.textContent = '[' + time + '] ' + message;
    box.appendChild( line );
    while( box.childNodes.length > 80 ){
      box.removeChild( box.firstChild );
    }
    box.scrollTop = box.scrollHeight;
  }

  function updateSelectionInfo(){
    var info = $( 'selection-info' );
    if( !cy ){ info.textContent = '（未选择）'; return; }

    var selected = cy.$( ':selected' );
    if( selected.empty() ){
      info.textContent = '（未选择）';
      return;
    }

    info.textContent = selected.map( function( ele ){
      return ele.id() + ( ele.isParent() ? ' (compound)' : ele.isEdge() ? ' (edge)' : '' );
    } ).join( ', ' );
  }

  function updateButtons(){
    $( 'btn-undo' ).disabled = history.length === 0;
    $( 'btn-redo' ).disabled = future.length === 0;
    $( 'btn-layout' ).textContent = layoutRunning ? '停止 cose 布局' : '运行 cose 动画布局';
  }

  // ---------------------------------------------------------------------------
  // Command wiring
  // ---------------------------------------------------------------------------
  function callerMapShellEdge( edge ){
    // The editor's mapping callback. The command validates that the returned id
    // is a direct child of the shell; returning null leaves the edge unmapped
    // and the selected unmappedEdges policy decides reject vs delete.
    var splitTo = edge.data( 'splitTo' );
    return splitTo == null ? null : splitTo;
  }

  function readOptions(){
    return {
      mapShellEdge: callerMapShellEdge,
      unmappedEdges: $( 'opt-unmapped' ).value,
      selfLoops: $( 'opt-loops' ).value,
      selectAfter: $( 'opt-select' ).value,
      stopLayouts: $( 'opt-stop-layout' ).checked
    };
  }

  function describeRecord( record ){
    var redirects = record.edges.filter( function( op ){ return op.op === 'redirect'; } );
    var deletes = record.edges.filter( function( op ){ return op.op === 'delete'; } );

    log( '拆分 ' + record.shellId + '：提升子节点 [' + record.children.map( function( c ){ return c.id; } ).join( ', ' ) + '] → ' + ( record.newParentId || 'root' ), 'ok' );
    redirects.forEach( function( op ){
      log( '  边 ' + op.id + ' 重定向：' + op.oldSource + '→' + op.oldTarget + '  =>  ' + op.newSource + '→' + op.newTarget + ( op.becomesLoop ? '（自环）' : '' ), 'info' );
    } );
    deletes.forEach( function( op ){
      log( '  边 ' + op.id + ' 被删除（原因：' + op.reason + '），快照已存入撤销记录', 'warn' );
    } );
    if( record.layout ){
      log( '  布局协调：停止活动布局 ' + record.layout.stoppedCount + ' 个，结构世代 epoch=' + record.layout.epoch, 'info' );
    }
  }

  function doSplit(){
    var parents = cy.$( ':selected' ).nodes( ':parent' );

    if( parents.length !== 1 ){
      log( '请先选中恰好一个复合分组（当前选中的 compound 节点数：' + parents.length + '）。', 'err' );
      return;
    }

    try {
      var record = cy.splitCompound( parents[ 0 ], readOptions() );
      history.push( record );
      future.length = 0;
      describeRecord( record );
      updateButtons();
      updateSelectionInfo();
    } catch( err ){
      // Validation failure: nothing was committed.
      log( '拆分被拒绝，图未做任何修改：' + ( err.message || err ), 'err' );
      if( err.issues ){
        err.issues.forEach( function( issue ){
          log( '  • [' + issue.code + '] ' + issue.message, 'err' );
        } );
      }
    }
  }

  function doUndo(){
    var record = history.pop();
    if( !record ){
      log( '没有可撤销的拆分命令。', 'warn' );
      return;
    }

    var result = record.undo( {
      onConflict: function( c ){
        log( '  冲突 [' + c.code + '] ' + c.message, 'warn' );
      }
    } );

    future.push( record );
    log( '撤销 ' + record.shellId + '：恢复 ' + result.restored.length + ' 项，冲突 ' + result.conflicts.length + ' 个。', result.conflicts.length ? 'warn' : 'ok' );
    updateButtons();
    updateSelectionInfo();
  }

  function doRedo(){
    var record = future.pop();
    if( !record ){
      log( '没有可重做的命令。', 'warn' );
      return;
    }

    var result = record.redo( {
      onConflict: function( c ){
        log( '  冲突 [' + c.code + '] ' + c.message, 'warn' );
      }
    } );

    if( result.conflicts.length > 0 ){
      future.push( record ); // keep it available
      log( '重做被冲突阻止，未覆盖其他编辑。', 'err' );
    } else {
      history.push( record );
      log( '重做拆分 ' + record.shellId + '。', 'ok' );
    }

    updateButtons();
    updateSelectionInfo();
  }

  function addUnmappedEdge(){
    var parents = cy.$( ':selected' ).nodes( ':parent' );

    if( parents.length !== 1 ){
      log( '请先选中一个复合分组，再添加未映射壳边。', 'err' );
      return;
    }

    var shellId = parents[ 0 ].id();
    var id = 'extra-unmapped-' + Date.now();

    cy.add( { group: 'edges', data: { id: id, source: shellId, target: 'company' } } );
    log( '已添加未映射壳边 ' + id + '：' + shellId + ' → company（回调对该边返回 null）。', 'info' );
    log( '现在点击「拆分选中分组」：unmappedEdges=reject 会整体拒绝；把策略切到 delete 后重试会显式删除它。', 'info' );
  }

  function toggleLayout(){
    if( layoutRunning ){
      if( layoutHandle && typeof layoutHandle.stop === 'function' ){
        layoutHandle.stop();
      }
      return;
    }

    layoutHandle = cy.layout( {
      name: 'cose',
      animate: true,
      fit: false,
      randomize: false,
      numIter: 3000,
      animationThreshold: 100
    } );
    layoutHandle.run();
    log( 'cose 动画布局已启动；拆分命令会在提交前停止它。', 'info' );
  }

  function reset(){
    if( cy && !cy.destroyed() ){
      cy.destroy();
    }

    history = [];
    future = [];
    layoutHandle = null;
    layoutRunning = false;
    $( 'log' ).innerHTML = '';
    initCy();
    log( '示例图已重置。', 'info' );
  }

  // ---------------------------------------------------------------------------
  // Core bootstrap
  // ---------------------------------------------------------------------------
  function initCy(){
    cy = cytoscape( {
      container: $( 'cytoscape' ),
      elements: buildElements(),
      style: STYLESHEET,
      layout: { name: 'preset', fit: true, padding: 50 }
    } );

    // Expose for console experimentation / headless browser checks.
    window.cy = cy;

    cy.on( 'select unselect', updateSelectionInfo );

    cy.on( 'compoundsplit', function( evt, payload ){
      if( payload && payload.record ){
        updateSelectionInfo();
      }
    } );

    cy.on( 'layoutstart', function(){
      layoutRunning = true;
      updateButtons();
    } );

    cy.on( 'layoutstop', function(){
      layoutRunning = false;
      layoutHandle = null;
      updateButtons();
    } );

    // Default demo selection: the nested shell.
    cy.$( '#alpha' ).select();
    cy.fit( cy.elements(), 40 );
    updateSelectionInfo();
    updateButtons();
  }

  $( 'btn-split' ).addEventListener( 'click', doSplit );
  $( 'btn-undo' ).addEventListener( 'click', doUndo );
  $( 'btn-redo' ).addEventListener( 'click', doRedo );
  $( 'btn-reset' ).addEventListener( 'click', reset );
  $( 'btn-layout' ).addEventListener( 'click', toggleLayout );
  $( 'btn-add-unmapped' ).addEventListener( 'click', addUnmappedEdge );

  initCy();
  log( '示例已加载：三层嵌套分组，橙色虚线框 team-alpha 已选中。', 'ok' );
  log( '映射回调读取每条壳边的 data.splitTo；未映射不会随机接第一个子节点。', 'info' );
})();

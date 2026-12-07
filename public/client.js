(function(root){
  root.PageClient={
    boot(state){
      // A snapshot page carries a capsule and continues from that exact
      // version/source-locale view. Pages produced by the store-less legacy
      // path have no capsule; they keep the old instance behavior.
      const translator=state.capsule?Polyglot.hydrate(state.capsule):new Polyglot(state);
      let count=state.count==null?2:state.count;
      const cards=document.getElementById('cards');
      function draw(){
        cards.innerHTML=Views.renderCards(translator,count);
        cards.querySelector('#increment').onclick=()=>{count++;draw();};
      }
      draw();
      return translator;
    }
  };
})(window);

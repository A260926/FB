// 预览保持器：草稿无效时保留上一版成功预览，并标注预览来源版本。
// 保存的是当时渲染出的结果（节点与文本），不会把当前变量套进旧语法重新渲染。

export function createPreviewKeeper() {
  let lastGood = null; // { version, nodes, text }
  return {
    /**
     * @param {number} version 当前草稿版本号
     * @param {{nodes:Array, text:string, errors:Array}} result 当前草稿的渲染结果
     * @returns {{nodes:Array, text:string, errors:Array, stale:boolean, sourceVersion:number|null}}
     */
    update(version, result) {
      if (result && Array.isArray(result.errors) && result.errors.length === 0) {
        lastGood = { version, nodes: result.nodes, text: result.text };
        return { nodes: result.nodes, text: result.text, errors: [], stale: false, sourceVersion: version };
      }
      const errors = result?.errors ?? [];
      if (lastGood) {
        return { nodes: lastGood.nodes, text: lastGood.text, errors, stale: true, sourceVersion: lastGood.version };
      }
      return { nodes: [], text: '', errors, stale: true, sourceVersion: null };
    },
    reset() {
      lastGood = null;
    },
  };
}

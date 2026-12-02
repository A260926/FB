T("tape")
=========
{ar}{stereo} Tape edit

## Description ##
ja: 磁気テープを切り貼りする要領で音声データを編集します。

```timbre
timbre.rec(function(output) {
  
  var gen = T("PluckGen", {env:T("adsr", {r:100})});
  var mml = "o3 l8 d0grf0b-rg0<c4.> d0grf0b-ra-0<d->g0<c2> d0grf0b-rg0<c4.>f0b-rd0g2..";
  
  T("mml", {mml:mml}, gen).on("ended", function() {
    output.done();
  }).start();
  
  var synth = gen;
  synth = T("dist", {pre:60, post:-12}, synth);
  
  output.send(synth);
  
}).then(function(result) {
  
  var tape = T("tape", {tape:result}).tape;
  
  var tapes = tape.split(32);
  
  tapes = tapes.map(function(t) {
    return t.loop(4);
  });
  
  tape = timbre.modules.Scissor.join(tapes);
  
  T("tape", {tape:tape, loop:true}).play();
  
});
```

#### Tapeオブジェクト / scissor名前空間で可能な操作 ####

- **slice(start, length)** *(alias: cut)* — 秒ベースの従来呼び出し
- **slice(start, length, samplerate)** — 第3引数に出力サンプルレートを渡すと `start` / `length` をそのレートのフレーム数として半開区間 `[start, start + length)` を切り出す
- **sliceFrames(samplerate, startFrame, endFrame)** — 出力サンプルレートと半開フレーム区間 `[startFrame, endFrame)` を指定するフレーム単位の切り出し
- **frameCount(samplerate)** — そのレートのタイムラインで実際に再生されるフレーム数
- **exportPCM(samplerate, startFrame, endFrame)** — 半開フレーム区間を `TapeStream` でオフラインレンダリング（pan と浮動小数点フォーマットはそのまま）
- **concat(other)**
- **loop(count)**  *(alias: times)*
- **split(count)**
- **fill(duration)**
- **replace(start, length, replaced)**
- **reverse()**
- **pitch(pitch)**
- **duration()**
- **timbre.modules.Scissor.join(tapes)**
- **timbre.modules.Scissor.scilence(duration)**

フレーム単位の切り出しはメタデータだけを書き換え、元テープの PCM を新しい配列に展開しません。
反転・ピッチ変更・複数の元サンプルレートが混在していても、切り出したテープを `TapeStream`
で再生した結果は、元テープの再生結果の該当フレームと 1 サンプルずつ一致します。二度切り
（切り出したテープをさらに切り出す）場合も、合成されたウィンドウを一度で切り出した結果と
完全に一致します。

## Source ##
https://github.com/mohayonao/timbre.js/blob/master/src/objects/tape.js

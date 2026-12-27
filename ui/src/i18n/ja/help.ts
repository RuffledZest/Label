/** The "?" cards (help/topics.ts). */
export const help: Readonly<Record<string, string>> = {
  "What is this?": "これは何？",
  "More in the guide": "ガイドで詳しく見る",
  // ---- Audio load
  "How much of its time Label needs to make the sound. Up to about 70% is fine. Near 100% it can't keep up, and you hear clicks and gaps.":
    "音を作るのに使っている時間の割合です。70%くらいまでは問題ありません。100%に近づくと間に合わなくなり、ノイズや音切れが起こります。",
  "Freeze a track": "トラックをフリーズ",
  "Right-click its header. It plays a finished recording of itself, which costs almost nothing, until you unfreeze it.":
    "ヘッダーを右クリックします。解除するまで、書き出した音を再生するので、負荷がほとんどかかりません。",
  "A larger buffer": "バッファを大きくする",
  "In Audio Settings. Label gets more time for each piece of sound; what you play live is heard a little later.":
    "オーディオ設定で変更します。音を作る時間に余裕ができますが、演奏した音が少し遅れて聞こえます。",
  "The list": "リスト",
  "The heaviest instruments and effects are at the top. Click one to go to its track.": "負荷の高い音源とエフェクトが上に並びます。クリックするとそのトラックへ移動します。",
  // ---- Writing notes
  "Writing notes": "ノートを書く",
  "Up is higher, right is later. Click to write a note, drag it to move it, drag its edge to make it longer.":
    "上ほど高く、右ほど後の音です。クリックで書き、ドラッグで動かし、端をドラッグして長さを変えます。",
  "Key and scale": "キーとスケール",
  "The notes that belong together in your song, C major say. Rows outside them are dark. It only guides you: you can still write anywhere.":
    "曲の中でなじむ音の集まりです（Cメジャーなど）。含まれない行は暗くなります。目安なので、どこにでも書けます。",
  "On, a click on a dark row lands on the nearest row that is in the key, and moved notes skip the dark ones.":
    "オンにすると、暗い行をクリックしても一番近いキーの音に入り、動かしたノートも暗い行を飛ばします。",
  "One click writes several notes that sound good together. Triad in key picks the ones that fit your song.":
    "1回のクリックで、よく響き合う音をまとめて書きます。「キー内のトライアド」は曲に合う音を選びます。",
  "Shows faintly what your other tracks play at the same time, to write along with.": "同じ時間に他のトラックが鳴らす音を薄く表示します。合わせて書くときに使います。",
  "Moves notes onto the grid, so a part played by hand is in time.": "ノートをグリッドに合わせ、手で弾いた演奏のタイミングを整えます。",
  // ---- Drum steps
  "Drum steps": "ドラムのステップ",
  "Each row is a drum, each square a moment in the bar. Click a square to put a hit there, and again to take it away.":
    "行がドラム、マスが小節の中のタイミングです。クリックで音を入れ、もう一度クリックすると消えます。",
  "A first beat": "はじめてのビート",
  "With a step of 1/16: the kick on squares 1 and 9, the snare on 5 and 13, the closed hat on every other square.":
    "ステップ1/16で、キックを1と9、スネアを5と13、クローズドハットを1つおきに入れます。",
  "Drag a hit up or down. A few quieter hits make a beat sound less like a machine.": "音を上下にドラッグします。弱い音を少し混ぜると、機械的に聞こえにくくなります。",
  "Step": "ステップ",
  "How long a square is. A smaller one gives fast hat rolls.": "1マスの長さです。短くすると速いハットの連打ができます。",
  // ---- The Vocal Editor
  "The Vocal Editor": "ボーカルエディター",
  "Each note is a syllable the voice sings: how high it is, and how long. Double-click a note to type its word.":
    "ノート1つが歌う1音節で、高さと長さを表します。ダブルクリックで歌詞を入力します。",
  "Type a whole line; its syllables are laid on the notes in order.": "1行まとめて入力すると、音節が順にノートへ入ります。",
  "Draw how the voice slides between notes. Alt-drag gives a part back to the voice.": "音と音のつながり方を描きます。Alt+ドラッグでその部分を自動に戻します。",
  "The lanes below": "下のレーン",
  "Loudness, breath, tension and more, drawn over time. Leave them and the voice sings as it was made.":
    "音量、息、張りなどを時間に沿って描きます。何もしなければ、歌声はもとのまま歌います。",
  "Striped notes": "しま模様のノート",
  "The voice is still being prepared there. In red: it couldn't sing that.": "歌声を準備しているところです。赤いしまは、歌えなかったところです。",
  // ---- Takes
  "Takes": "テイク",
  "Several tries at the same part, one under another. The comp on top is what you hear, put together from the best bits of each.":
    "同じパートを何度か録ったものが縦に並びます。一番上のコンプが聞こえる音で、良いところを集めたものです。",
  "Make takes": "テイクを録る",
  "Drag a range along the top of the ruler (2 seconds or longer), turn on Loop and record. Each time round is a take.":
    "ルーラーの上端をドラッグして2秒以上の範囲を作り、ループをオンにして録音します。1周が1テイクになります。",
  "Choose": "選ぶ",
  "Drag across the part of a take you like. Click a take's name to use all of it.": "気に入ったところをドラッグします。テイクの名前をクリックすると全体を使います。",
  "When you're happy: the comp becomes ordinary clips.": "決まったら実行します。コンプが普通のクリップになります。",
  // ---- The mixer
  "The mixer": "ミキサー",
  "One strip for each track, and Master at the right, which everything goes through. A strip's sound passes from top to bottom.":
    "トラックごとに1本のストリップがあり、すべての音は右端のマスターを通ります。音は上から下へ流れます。",
  "Fader": "フェーダー",
  "How loud the track is. Start with every one a little down, and bring up what matters most.": "トラックの音量です。全体を少し下げてから、大事なものを上げていきます。",
  "Left or right. Spread guitars and keys; keep the kick, bass and main voice in the middle.":
    "音の左右の位置です。ギターや鍵盤は広げ、キック、ベース、メインの歌は中央に置きます。",
  "They change this track only: an EQ to clear space, a compressor to even out the loudness.":
    "このトラックだけを変えます。EQで音のすき間を作り、コンプレッサーで音量をそろえます。",
  "Sends": "センド",
  "Copies of the track sent to a bus, so many tracks can share one reverb.": "トラックの音をバスにも送ります。複数のトラックで1つのリバーブを共有できます。",
  "Meter": "メーター",
  "If Master reaches red, turn things down: the sound is cut off there.": "マスターが赤くなったら音量を下げます。そこで音がつぶれます。",
  // ---- Effects
  "Effects, side by side": "エフェクトの並び",
  "The sound passes through these from left to right, so their order matters.": "音は左から右へ順に通るので、並べる順番で結果が変わります。",
  "EQ": "EQ",
  "Turns the low, middle or high part of a sound up or down.": "音の低い、中くらい、高い部分をそれぞれ上げ下げします。",
  "Compressor": "コンプレッサー",
  "Turns the loud moments down, so the whole can be louder and steadier.": "大きいところを抑え、全体を安定させて大きくできるようにします。",
  "Reverb and Delay": "リバーブとディレイ",
  "A room around the sound, and echoes of it. A little goes a long way.": "部屋の響きと、やまびこです。少しで十分に効きます。",
  "A good order": "おすすめの順番",
  "EQ, then Compressor, then Reverb or Delay last.": "EQ、コンプレッサー、最後にリバーブかディレイ。",
  // ---- The browser
  "The browser": "ブラウザー",
  "Everything you can add to the song: your sound files, instruments and effects.": "曲に加えられるものがすべてあります。オーディオファイル、音源、エフェクトです。",
  "Listen first": "先に聞く",
  "Click a sound file to hear it before you use it.": "ファイルをクリックすると、使う前に音を確かめられます。",
  "Double-click, or drag it to a track or to an empty place below them.": "ダブルクリックするか、トラックまたはその下の空いた場所へドラッグします。",
  "Search": "検索",
  "Type part of a name.": "名前の一部を入力します。",
};

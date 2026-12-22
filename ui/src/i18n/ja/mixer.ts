/** The mixer: strips, sends, effects and their presets, loudness. Effect and control names come
    from the engine and stay in English, as plugins' do. */
export const mixer: Readonly<Record<string, string>> = {
  "Close mixer (X)": "ミキサーを閉じる (X)",
  "Close (X)": "閉じる (X)",
  "Click an effect to edit it · drag to move it (Alt: copy) · Ctrl+click names to move faders together · double-click a fader or send for its default · X toggles the mixer":
    "エフェクトをクリックで編集 · ドラッグで移動 (Alt: コピー) · 名前をCtrl+クリックでフェーダーをまとめて操作 · フェーダーやセンドはダブルクリックで初期値 · Xでミキサーを開閉",
  "{name} (Ctrl+click to select faders that move together)": "{name} (Ctrl+クリックで、一緒に動かすフェーダーを選択)",
  "{name}: presets": "{name}: プリセット",
  "Frozen: it plays a rendered file of its sound. Unfreeze it (the snowflake by its name) to change its effects.":
    "フリーズ済み: 書き出した音を再生しています。エフェクトを変更するには、名前の横の雪の結晶で解除してください。",

  // ---- A strip
  "1 track": "1トラック",
  "{count} tracks": "{count}トラック",
  "A VCA: its fader moves the faders of the tracks in it (their sends follow); they don't play through it":
    "VCA: このフェーダーで中のトラックのフェーダーを動かします (センドも連動)。音はここを通りません",
  "The tracks in this folder play through its pan, fader, mute and solo": "このフォルダーのトラックの音は、フォルダーのパン、フェーダー、ミュート、ソロを通ります",
  "Automation: Read plays the curves; Touch, Latch and Write record the controls you move while playing":
    "オートメーション: Readはカーブを再生します。Touch、Latch、Writeは、再生中に動かした操作を記録します",
  "Automation mode for {name}": "{name}のオートメーションモード",
  "Read": "Read",
  "Touch": "Touch",
  "Latch": "Latch",
  "Write": "Write",
  "Input trim: the level going into the effects (double-click for 0 dB)": "インプットトリム: エフェクトに入る音量 (ダブルクリックで0 dB)",
  "Input trim for {name}": "{name}のインプットトリム",
  "A VCA has no pan: its tracks keep their own": "VCAにパンはありません。中のトラックのパンがそのまま使われます",
  "No pan": "パンなし",
  "Pan for {name}": "{name}のパン",
  "Invert the phase of {name}": "{name}の位相を反転",
  "Phase invert: flips the track's waveform (for a mic that cancels another)": "位相反転: トラックの波形を上下に反転します (マイク同士が打ち消し合うときに)",
  "Make {name} a VCA": "{name}をVCAにする",
  "VCA: the folder's fader moves its tracks' faders (and their sends) instead of summing them":
    "VCA: 音をまとめる代わりに、フォルダーのフェーダーで中のトラックのフェーダー (とセンド) を動かします",
  "Master": "マスター",
  "Master volume": "マスターの音量",

  // ---- Effects
  "Add effect": "エフェクトを追加",
  "+ Effect": "+ エフェクト",
  "Bypass": "バイパス",
  "Bypass {name}": "{name}をバイパス",
  "Turn on": "オンにする",
  "Turn On": "オンにする",
  "Turn on {name}": "{name}をオンにする",
  "Open {name}": "{name}を開く",
  "Edit {name}": "{name}を編集",
  "Remove": "取り除く",
  "Remove {name}": "{name}を取り除く",
  "{name} crashed. Click to reload it": "{name}がクラッシュしました。クリックで再読み込み",
  "· crashed": "· クラッシュ",
  "{name} options": "{name}のオプション",
  "Reload": "再読み込み",
  "Open Window": "ウィンドウを開く",
  "Effects of {track}": "{track}のエフェクト",
  "The current track's effects, side by side ({key})": "選択中のトラックのエフェクトを横に並べて表示 ({key})",
  "Frozen: unfreeze the track to change its effects": "フリーズ中: エフェクトを変更するにはフリーズを解除してください",
  "The sound passes from left to right · drag a title to reorder (Alt: copy)": "音は左から右へ通ります · タイトルをドラッグで並べ替え (Alt: コピー)",
  "Close the effects panel": "エフェクトパネルを閉じる",
  "Select a track to see its effects.": "トラックを選択すると、エフェクトが表示されます。",
  "Show {name}'s controls": "{name}の設定を表示",
  "Fold {name} to its title": "{name}をタイトルだけに折りたたむ",
  "{name} crashed. The rest of the song still plays.": "{name}がクラッシュしました。曲のほかの部分はそのまま再生されます。",
  "Its controls are in its own window.": "設定はプラグインのウィンドウにあります。",
  "No effects yet. Add one here, or drag one in from the browser (B).": "エフェクトはまだありません。ここで追加するか、ブラウザー (B) からドラッグしてください。",
  "Presets and A/B…": "プリセットとA/B…",
  "Run inside Label (faster, no crash protection)": "Label内で動かす (高速、クラッシュ保護なし)",
  "Key": "キー",
  "Sidechain: another track's sound drives this effect (a compressor on the bass that ducks when the kick plays, or a gate that opens with it). The key track's level after its fader counts; muted, it still drives it (a silent trigger track).":
    "サイドチェイン: 別のトラックの音でこのエフェクトを動かします (キックに合わせてベースを下げるコンプレッサー、キックで開くゲートなど)。フェーダーを通った後の音量で働き、ミュートしていても働きます (音を出さないトリガー用トラック)。",

  // ---- Sends
  "+ Send": "+ センド",
  "Add a send from {name}": "{name}からのセンドを追加",
  "New Bus": "新規バス",
  "New Reverb Bus": "新規リバーブバス",
  "Missing bus": "見つからないバス",
  "Send from {track} to {bus}": "{track}から{bus}へのセンド",
  "Send to {bus} before the fader": "フェーダーの前から{bus}へ送る",
  "Remove the send to {bus}": "{bus}へのセンドを取り除く",
  "Pre": "プリ",
  "Pre-fader: the fader doesn't change what this sends (click for post-fader)": "プリフェーダー: フェーダーを動かしても送る音量は変わりません (クリックでポストフェーダー)",
  "Post-fader: the fader turns this send down too (click for pre-fader)": "ポストフェーダー: フェーダーを下げると送る音量も下がります (クリックでプリフェーダー)",

  // ---- Presets
  "{name} presets": "{name}のプリセット",
  "Presets ▾": "プリセット ▾",
  "No presets yet": "プリセットはまだありません",
  "Save Preset…": "プリセットを保存…",
  "Preset name": "プリセット名",
  "Replace": "置き換え",
  "A preset with that name exists.": "同じ名前のプリセットがあります。",
  "Compare A/B: {side} is playing": "A/Bを比較: {side}を再生中",
  "A/B: switch between two versions of the settings (the first switch copies A to B)": "A/B: 2つの設定を切り替えます (最初の切り替えでAがBにコピーされます)",

  // ---- The drum kit's pads
  "Drum pads": "ドラムパッド",
  "Whole kit": "キット全体",
  "Drag and drop works in the app window. Use Load Sound instead.": "ドラッグ&ドロップはアプリのウィンドウで使えます。代わりに「音を読み込む」を使ってください。",
  "{name}: its file is missing, so it's silent. Load a sound or reset the pad.": "{name}: ファイルが見つからないため鳴りません。音を読み込むか、パッドをリセットしてください。",
  "{name} (note {note}) · drop a sound here to use it": "{name} (ノート {note}) · 音声ファイルをドロップして使えます",
  "Missing": "見つかりません",
  "Settings of {name}": "{name}の設定",
  "Pad name": "パッド名",
  "Load Sound…": "音を読み込む…",
  "Loading…": "読み込み中…",
  "Choose an audio file for this pad; more than one fill the pads after it. They are copied into the song.":
    "このパッドの音声ファイルを選びます。複数選ぶと、続くパッドにも入ります。ファイルは曲にコピーされます。",
  "Back to the standard kit's sound and settings": "標準キットの音と設定に戻す",
  "Level": "レベル",
  "Tune": "チューン",
  "Decay": "ディケイ",
  "Full": "最後まで",
  "Stops with": "チョーク",
  "Pads in the same group stop each other, as a closed hi-hat stops the open one": "同じグループのパッドは互いに音を止めます (クローズハイハットがオープンハイハットを止めるように)",
  "Nothing": "なし",
  "Group {number}": "グループ{number}",
  "Stop when the note ends": "ノートの終わりで止める",
  "Off: the sound rings to its end however short the note is": "オフ: ノートが短くても、音は最後まで鳴ります",

  // ---- Loudness
  "Loudness isn't measured while 32 or more outputs are open. Choose an output pair in Audio settings.": "32以上の出力を開いている間、ラウドネスは測定されません。オーディオ設定で出力の組を選んでください。",
  "Loudness of everything Label plays out (EBU R128), the click and monitored inputs included. Integrated: since playback started at the top; M: the last 0.4 s; S: the last 3 s; TP: true peak. Click to start again.":
    "Labelが出すすべての音のラウドネス (EBU R128) です。クリックとモニター中の入力も含みます。Integrated: 先頭から再生を始めてからの全体、M: 直近0.4秒、S: 直近3秒、TP: トゥルーピーク。クリックで測り直します。",
  "Loudness: integrated {integrated} LUFS, momentary {momentary}, short-term {shortTerm}, true peak {truePeak} dBTP. Reset":
    "ラウドネス: 全体 {integrated} LUFS、モーメンタリー {momentary}、ショートターム {shortTerm}、トゥルーピーク {truePeak} dBTP。リセット",
};

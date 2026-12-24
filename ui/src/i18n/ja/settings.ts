/** Settings (Audio, MIDI, Editing; the Shortcuts tab's texts are in shortcuts.ts). */
export const settings: Readonly<Record<string, string>> = {
  "Settings": "設定",
  "Done": "完了",
  "None": "なし",
  "none": "なし",

  // ---- Audio
  "Reading audio devices…": "オーディオデバイスを読み込んでいます…",
  "Driver": "ドライバー",
  "Windows Audio (shared)": "Windows Audio (共有)",
  "Plays alongside other apps. The safe default.": "ほかのアプリと同時に音を出せます。迷ったらこれを選んでください。",
  "Windows Audio (shared, low latency)": "Windows Audio (共有、低レイテンシー)",
  "Plays alongside other apps with smaller buffers, where the device supports it.": "ほかのアプリと同時に音を出しながら、対応するデバイスではより小さいバッファーを使います。",
  "Windows Audio (exclusive)": "Windows Audio (排他)",
  "Low latency without an ASIO driver. Other apps go silent while Label uses the device.": "ASIOドライバーなしで低レイテンシーになります。Labelがデバイスを使っている間、ほかのアプリの音は出ません。",
  "ASIO (audio interfaces)": "ASIO (オーディオインターフェイス)",
  "Your interface's own driver: the lowest latency, and all of its inputs and outputs. Other apps may go silent while Label uses it.":
    "オーディオインターフェイス専用のドライバーです。レイテンシーが最も低く、すべての入出力を使えます。Labelが使っている間、ほかのアプリの音が出なくなることがあります。",
  "Core Audio": "Core Audio",
  "macOS's own audio system: built-in speakers, headphones and audio interfaces.": "macOS標準のオーディオです。内蔵スピーカー、ヘッドホン、オーディオインターフェイスで使えます。",
  "ALSA": "ALSA",
  "Linux's audio system. The default device plays through PipeWire or PulseAudio alongside other apps; a \"Direct hardware device\" talks to the interface itself, with all of its outputs, and other apps go silent.":
    "Linuxのオーディオです。既定のデバイスはPipeWireまたはPulseAudioを通り、ほかのアプリと同時に音を出せます。「Direct hardware device」はインターフェイスを直接使い、すべての出力を使えますが、ほかのアプリの音は出ません。",
  "JACK (pro audio)": "JACK (プロオーディオ)",
  "Plays through a running JACK server (or PipeWire's JACK support), with the lowest latency on Linux. Start the server first.":
    "起動中のJACKサーバー (またはPipeWireのJACK機能) を通ります。Linuxで最もレイテンシーが低くなります。先にサーバーを起動してください。",
  "Interface": "インターフェイス",
  "Output": "出力",
  "Windows default": "Windowsの既定",
  "macOS default": "macOSのデフォルト",
  "System default": "システムの既定",
  "Windows": "Windows",
  "macOS": "macOS",
  "the system": "システム",
  "the Windows default microphone": "Windowsの既定のマイク",
  "the macOS default microphone": "macOSのデフォルトのマイク",
  "the system's default microphone": "システムの既定のマイク",
  "The interface Label plays and records through.": "Labelが再生と録音に使うオーディオインターフェイスです。",
  "Follows whatever {system} uses, and switches with it.": "{system}が使っている出力に合わせ、切り替わると一緒に切り替わります。",
  "Stays on this device even if {system} switches.": "{system}の出力が切り替わっても、このデバイスを使い続けます。",
  "Main outputs": "メイン出力",
  "The outputs the song plays through (your speakers or headphones).": "曲を再生する出力 (スピーカーまたはヘッドホン) です。",
  "Input": "入力",
  "All of the interface's inputs open with it; each audio track picks one (or a stereo pair) under its name.":
    "インターフェイスのすべての入力が使えます。各オーディオトラックの名前の下で、入力 (またはステレオの組) を選びます。",
  "What tracks record from. Arming a track picks {microphone} if none is chosen.": "トラックが録音する入力です。選んでいない場合は、録音待機にすると{microphone}が選ばれます。",
  "Sample rate": "サンプルレート",
  "Buffer size": "バッファーサイズ",
  "{size} samples · {ms} ms": "{size}サンプル · {ms} ms",
  "Smaller buffers respond faster but need more CPU; raise it if you hear crackles.": "小さいほど反応が速くなりますが、CPUの負荷が増えます。プチプチとノイズが聞こえる場合は大きくしてください。",
  "{device} settings…": "{device}の設定…",
  "Playing through {device} at {rate}, {ms} ms output latency.": "{device}で再生中 ({rate}、出力レイテンシー {ms} ms)。",
  "No audio output is open.": "オーディオ出力が開いていません。",

  // ---- MIDI
  "Reading MIDI settings…": "MIDI設定を読み込んでいます…",
  "Keyboards": "キーボード",
  "MIDI keyboards": "MIDIキーボード",
  "No MIDI keyboard connected.": "MIDIキーボードが接続されていません。",
  "Looking…": "検索中…",
  "Look again": "再検索",
  "Every keyboard that's on plays the selected (or armed) tracks. Plugged one in? Look again.":
    "オンにしたキーボードで、選択中 (または録音待機中) のトラックを演奏できます。新しく接続したときは「再検索」を押してください。",
  "Selected track": "選択中のトラック",
  "Plays MIDI without arming": "録音待機にしなくてもMIDIを演奏",
  "The selected instrument or vocal track plays your MIDI keyboard and musical typing (Ctrl+K), and records with R. Armed tracks play too.":
    "選択中のインストゥルメントまたはボーカルのトラックで、MIDIキーボードやパソコンのキーボード (Ctrl+K) の演奏が鳴り、Rで録音できます。録音待機中のトラックも鳴ります。",
  "Only armed instrument and vocal tracks play your MIDI keyboard and musical typing (Ctrl+K).":
    "録音待機中のインストゥルメントとボーカルのトラックだけで、MIDIキーボードやパソコンのキーボード (Ctrl+K) の演奏が鳴ります。",
  "Over a clip": "クリップへの重ね録り",
  "Merge new notes in": "新しい音符を加える",
  "Replace what was there": "元の音符を置き換える",
  "Recording over a MIDI clip adds what you play to its notes.": "MIDIクリップの上に録音すると、演奏した音符が元の音符に加わります。",
  "Recording over a MIDI clip clears the stretch you record and puts what you play there.": "MIDIクリップの上に録音すると、録音した範囲の音符が消え、演奏した音符に置き換わります。",
  "Loop recording": "ループ録音",
  "Each pass is a take": "1周ごとに1テイク",
  "Recording with looping on keeps every pass as a take of one clip; the clip's Take menu picks the one that plays. What was there before is the first take.":
    "ループ中に録音すると、1周ごとに1つのクリップのテイクとして残ります。再生するテイクは、クリップのテイクメニューで選びます。元からあった内容は最初のテイクになります。",
  "Recording with looping on adds each pass to the last.": "ループ中に録音すると、各周の演奏が前の周に重なります。",
  "Recording with looping on keeps only the last pass.": "ループ中に録音すると、最後の周だけが残ります。",
  "Quantize": "クオンタイズ",
  "Off (as played)": "オフ (演奏したまま)",
  "1/4 notes": "4分音符",
  "1/8 notes": "8分音符",
  "1/8 triplets": "8分3連符",
  "1/16 notes": "16分音符",
  "1/32 notes": "32分音符",
  "Recorded and captured notes keep the timing you played.": "録音やキャプチャした音符は、演奏したタイミングのままになります。",
  "Recorded and captured notes start on the nearest step of this grid.": "録音やキャプチャした音符の始まりが、このグリッドの最も近い位置にそろいます。",
  "Key to sound": "鍵盤から音まで",
  "Measure": "測定",
  "Measuring…": "測定中…",
  "How long a key takes to sound through the selected track. A plugin protected in a helper adds one buffer; a smaller buffer, or Run inside Label, is faster. Bluetooth headphones are later still, often by 100 to 200 ms the computer can't see: use wired ones to play live.":
    "鍵盤を押してから、選択中のトラックの音が出るまでの時間です。別プロセスで保護されたプラグインは、バッファー1つ分遅くなります。バッファーを小さくするか、プラグインをLabel内で動かすと速くなります。Bluetoothヘッドホンではさらに遅れ、多くは100～200 msですが、コンピューターからは分かりません。演奏するときは有線のものを使ってください。",
  "About {total} ms on {track}: {engine} ms in Label (at most {worst}), {output} ms in the audio device.": "{track}で約{total} ms: Label内で{engine} ms (最大{worst})、オーディオデバイスで{output} ms。",

  // ---- Editing
  "Reading editing settings…": "編集の設定を読み込んでいます…",
  "Overlaps": "重なり",
  "Crossfade overlapping audio clips": "重なったオーディオクリップをクロスフェード",
  "Where two audio clips on a track overlap, one fades out as the other fades in.": "同じトラックでオーディオクリップが重なると、片方がフェードアウトしながら、もう片方がフェードインします。",
  "Overlapping audio clips on a track both play over the overlap.": "同じトラックでオーディオクリップが重なると、重なった部分では両方が鳴ります。",
  "Clip edges": "クリップの端",
  "Short fades so cuts never click": "短いフェードでノイズを防ぐ",
  "Every audio clip fades in and out over 5 ms, even with no fade drawn. The fade handles still show your own fades.":
    "フェードを付けていないオーディオクリップも、始まりと終わりの5 msがフェードします。フェードハンドルには、自分で付けたフェードだけが表示されます。",
  "Audio clips start and stop exactly at their edges. A cut in the middle of a sound can click.": "オーディオクリップは端ちょうどで始まり、終わります。音の途中で切ると、プチッとノイズが出ることがあります。",
  "Normalize to": "ノーマライズの基準",
  "{db} dB peak": "ピーク {db} dB",
  "Normalize (in an audio clip's menu) sets the clip's gain so its loudest moment reaches this level.":
    "ノーマライズ (オーディオクリップのメニュー) は、最も大きい部分がこのレベルになるようにクリップのゲインを合わせます。",
  "Offer an imported file's tempo": "読み込んだファイルのテンポを提案",
  "When the first audio file goes into an empty song, Label listens for its tempo and offers to set the song to it.":
    "空のソングに最初のオーディオファイルを入れると、Labelがテンポを検出し、ソングのテンポを合わせるか確認します。",
  "Importing never offers a tempo. Clip Tempo… (in an audio clip's menu) still shows what a file sounds like.":
    "読み込んでもテンポは提案しません。検出したテンポは、オーディオクリップのメニューの「クリップのテンポ…」で確認できます。",

  // ---- Language
  "The translation is in progress: texts not translated yet are in English.": "翻訳は作業中です。まだ翻訳されていない部分は英語で表示されます。",
  "Size of everything": "表示サイズ",
  "The window is too small for {chosen}%: it's at {shown}% now, and grows with the window.":
    "ウィンドウが小さいため{chosen}%では表示できません。現在は{shown}%で、ウィンドウを広げると大きくなります。",
  "Sound effects": "音響効果",
  "Skip this computer's own (Dolby, loudness, equalisers)": "このコンピューターの効果を通さない（Dolby、ラウドネス、イコライザーなど）",
  "You hear the song as it will export, a little sooner. It may sound quieter than other apps.": "書き出される音のまま、少し早く聞こえます。ほかのアプリより小さく聞こえることがあります。",
  "The computer may boost and squash the song, so it can break up in loud parts and differ from its export.": "コンピューターが音を持ち上げて押しつぶすことがあり、大きな部分で音が割れたり、書き出した音と違って聞こえたりします。",
};

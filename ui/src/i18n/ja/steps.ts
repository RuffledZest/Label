// The names of undo steps (Edit → Undo …, the history), as the engine and the editors write them:
// see engineText.ts. tests/ui/engineText.test.ts checks that every one in engine/daw is here.
export const steps: Readonly<Record<string, string>> = {
  // Tracks, folders, buses and sends
  "Add Track": "トラックを追加", "Add Instrument Track": "音源トラックを追加", "Add Vocal Track": "ボーカルトラックを追加", "Add Bus": "バスを追加", "Add Send": "センドを追加", "Change Track Output": "トラックの出力先を変更", "Remove Send": "センドを取り除く",
  "Delete Track": "トラックを削除", "Duplicate Track": "トラックを複製", "Move Track": "トラックを移動", "Rename Track": "トラックの名前を変更", "Change Track Colour": "トラックの色を変更",
  "Add Folder": "フォルダーを追加", "Delete Folder": "フォルダーを削除", "Unpack Folder": "フォルダーを解除", "Move Folder": "フォルダーを移動", "Rename Folder": "フォルダーの名前を変更", "Change Folder Colour": "フォルダーの色を変更",
  "Make Folder a VCA": "フォルダーをVCAにする", "Make Folder Sum Its Tracks": "フォルダーで音をまとめる", "Track Volume": "トラックの音量", "Folder Volume": "フォルダーの音量", "VCA Volume": "VCAの音量", "Master Volume": "マスターの音量", "Volume": "音量", "Pan": "パン", "Send Level": "センドの量",
  "Move Faders": "フェーダーをまとめて動かす", "Write Automation": "オートメーションを書き込む", "MIDI Control": "MIDIコントロール", "Edit Song Notes": "曲のメモを編集", "Change Auto Pitch": "自動ピッチを変更", "Mute": "ミュート", "Solo": "ソロ",
  "Invert Phase": "位相を反転", "Phase Back to Normal": "位相を元に戻す", "Track Trim": "トラックのトリム", "Add Trim Lane": "トリムのレーンを追加", "Pre-Fader Send": "プリフェーダーセンド", "Post-Fader Send": "ポストフェーダーセンド",
  "Choose Input": "入力を選択", "Bounce in Place": "その場でバウンス", "Freeze {name}": "{name}をフリーズ", "Unfreeze {name}": "{name}のフリーズを解除",
  // Clips
  "Add MIDI Clip": "MIDIクリップを追加", "Move Clip": "クリップを移動", "Move Clips": "クリップを移動", "Trim Clip": "クリップの長さを変更", "Split Clip": "クリップを分割", "Split Clips": "クリップを分割",
  "Delete Clip": "クリップを削除", "Delete Clips": "クリップを削除", "Cut Clip": "クリップを切り取り", "Cut Clips": "クリップを切り取り", "Paste Clip": "クリップを貼り付け", "Paste Clips": "クリップを貼り付け",
  "Duplicate Clip": "クリップを複製", "Duplicate Clips": "クリップを複製", "Rename Clip": "クリップの名前を変更", "Join Clips": "クリップを結合", "Mute Clip": "クリップをミュート", "Unmute Clip": "クリップのミュートを解除",
  "Repeat Clip": "クリップを繰り返す", "Repeat Clips": "クリップを繰り返す", "Stop Repeating": "繰り返しをやめる", "Separate Repeats": "繰り返しを分ける", "Slip Clip": "クリップの中身を動かす", "Reverse Clip": "クリップを逆再生",
  "Stretch Clip": "クリップを伸縮", "Stretch Quality": "伸縮の音質", "Clip Gain": "クリップのゲイン", "Clip Pitch": "クリップのピッチ", "Clip Speed": "クリップの速度", "Clip Tempo": "クリップのテンポ", "Follow Tempo": "テンポに合わせる",
  "Play as Recorded": "録音どおりに再生", "Normalize": "ノーマライズ", "Fade": "フェード", "Add Warp Marker": "ワープマーカーを追加", "Move Warp Marker": "ワープマーカーを移動", "Remove Warp Marker": "ワープマーカーを取り除く",
  "Remove Warp Markers": "ワープマーカーを取り除く", "Slice to Drum Pads": "ドラムパッドにスライス", "Quantize Audio": "オーディオをクオンタイズ", "Turn into Notes": "ノートに変換", "Edit Pitch": "ピッチを編集",
  // Notes, lyrics and voices
  "Edit Notes": "ノートを編集", "Shift Lyrics": "歌詞をずらす", "Add Breath": "息継ぎを追加", "Add Note": "ノートを追加", "Add Chord": "和音を追加", "Move Note": "ノートを移動", "Move Notes": "ノートを移動", "Resize Note": "ノートの長さを変更", "Delete Note": "ノートを削除", "Delete Notes": "ノートを削除",
  "Cut Note": "ノートを切り取り", "Cut Notes": "ノートを切り取り", "Change Velocity": "ベロシティを変更", "Add Step": "ステップを追加", "Add Steps": "ステップを追加", "Remove Step": "ステップを取り除く", "Remove Steps": "ステップを取り除く",
  "Edit Controller": "コントローラーを編集", "Draw Curve": "カーブを描く", "Edit Lyric": "歌詞を編集", "Edit Lyrics Line": "歌詞の行を編集", "Enter Lyrics": "歌詞を入力", "Sing in English": "英語で歌う", "Sing in Japanese": "日本語で歌う", "Sing in Another Language": "別の言語で歌う",
  "Choose Voice Colour": "声色の選択",
  "Choose Clip Voice Colour": "クリップの声色の選択",
  "Choose Voice": "歌声を選択", "Add Harmony": "ハーモニーを追加", "Choose Clip Voice": "クリップの歌声を選択", "Use Track's Voice": "トラックの歌声を使う",
  // Recording and takes
  "Record": "録音", "Recover Recording": "録音を復元", "Capture MIDI": "演奏を取り込む", "Choose Take": "テイクを選択", "Comp Takes": "テイクをまとめる", "Keep Take": "テイクを残す", "Delete Take": "テイクを削除", "Copy Take to New Track": "テイクを新しいトラックへコピー", "Flatten Takes": "テイクを1つのクリップにする",
  // Tempo, markers, sections and the song
  "Change Tempo": "テンポを変更", "Add Tempo Change": "テンポ変更を追加", "Move Tempo Change": "テンポ変更を移動", "Remove Tempo Change": "テンポ変更を取り除く", "Glide Between Tempos": "テンポをなめらかに変化", "Stop Tempo Glide": "テンポのなめらかな変化を解除", "Set Key": "キーを指定",
  "Change Time Signature": "拍子を変更", "Add Time Signature Change": "拍子変更を追加", "Move Time Signature Change": "拍子変更を移動", "Remove Time Signature Change": "拍子変更を取り除く",
  "Add Marker": "マーカーを追加", "Move Marker": "マーカーを移動", "Change Marker": "マーカーを変更", "Rename Marker": "マーカーの名前を変更", "Delete Marker": "マーカーを削除", "Change Marker Colour": "マーカーの色を変更",
  "Move Section": "セクションを移動", "Duplicate Section": "セクションを複製", "Delete Section": "セクションを削除", "Set Range": "範囲を指定", "Change Range": "範囲を変更", "Remove Range": "範囲を取り除く",
  "Move Song End": "曲の終わりを移動", "Reset Song End": "曲の終わりを元に戻す",
  // Instruments, effects and automation
  "Change Sound": "音色を変更", "Change Drum Kit": "ドラムキットを変更", "Load Pads": "パッドに音を読み込む", "Reset Pad {name}": "{name}のパッドを元に戻す", "Load {name}": "{name}を読み込む",
  "Add {name}": "{name}を追加", "Remove {name}": "{name}を取り除く", "Move {name}": "{name}を移動", "Copy {name}": "{name}をコピー", "Bypass {name}": "{name}をバイパス", "Turn On {name}": "{name}をオン", "Change {name}": "{name}を変更",
  "Clear Key": "サイドチェインを解除", "Learn MIDI Control": "MIDIコントロールを割り当て", "Forget MIDI Control": "MIDIコントロールの割り当てを解除",
  "Edit Automation": "オートメーションを編集", "Clear Automation": "オートメーションを消去", "Add Automation Point": "オートメーションのポイントを追加", "Move Automation Point": "オートメーションのポイントを移動",
  "Delete Automation Point": "オートメーションのポイントを削除", "Bend Automation": "オートメーションのカーブを変更",
};

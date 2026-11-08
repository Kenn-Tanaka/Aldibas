# UI試験の製品リンク境界（R16e）

実施日: 2026-11-07

## 変更

PNGパレット／フルカラー設定ダイアログを`ui/IndexedSaveDialog.cpp`へ移し、`showIndexedSaveDialog`を公開入口とした。通常の保存処理と`PngIndexedSaveTest`が、`aldibas_ui`に含まれる同じ製品コードをリンクする。テストから`MainFrame.cpp`を直接includeする形をやめ、ダイアログの設定・取消と通常の保存コマンドを検証する。

## 検証

- Release製品・全試験EXEのビルド: 成功。
- `png_indexed_save`: 合格（6.45秒）。設定UIと通常保存、PNG-8既定値、明示フルカラー、失敗時の既存ファイル／文書／履歴保護、透過・ICC、取消、実UI保存を確認。
- 配布EXEは最新Release成果物へ更新した。ビルド出力と`Aldibas.exe`、`Aldibas-0.1-updated.exe`のSHA-256はすべて`ACE2BC0DC215486E3A268F9C0729113CF4CE82FB88E196AB7392F7B9369B3E2A`。FileVersion／ProductVersionは0.1。
- `git diff --check`: 成功（CRLF変換に関する警告のみ）。

## 残件

`ProcessingResponsivenessTest.cpp`は色調整／フィルタのダイアログ状態と応答性ジョブへ直接アクセスするため、MainFrame.cppの直接includeが1本残る。該当テストを製品コードリンクへ移すには処理画面状態・モーダル経路の独立化が必要で、後続作業とする。全体回帰・性能・実機出荷受け入れは未完了のため製品バージョンは0.1を維持する。

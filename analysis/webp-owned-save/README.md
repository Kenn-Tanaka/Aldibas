# R11b2b-1 WebP保存の所有ハンドル

2026-11-07、製品0.1。[ADR-0045](../../ADR.md#adr-0045)に従い、通常WebP保存を[OwnedTemporaryFile](../../src/io/OwnedTemporaryFile.cpp)へ接続した。

[WebP.cpp](../../src/io/WebP.cpp)はパス版とハンドル版で、既存のlibwebpエンコード・WebPMux・ICC・Exif dpiの生成を共通に使う。ハンドル版は空の所有ハンドルを複製し、生成結果をWriteFileで書き、FlushFileBuffersとCloseHandleを検査する。[WicImageIO::save](../../src/io/WicImageIO.cpp)は所有ハンドルをさらにflushし、同じ実体をReplaceExistingで確定する。可逆・非可逆、透過と16bit原本から8bitへの変換も従来の演算を使う。

## 検証

[WebPSaveFailureTest](../../src/tests/WebPSaveFailureTest.cpp)では8／16bit・透過・ICC付き原本について、書込み・flush・closeの失敗を注入し、実際の保存先ロックで確定失敗を起こす。既存／新規出力先、既存ファイル、文書の画素・ICC・保存先・設定・dirty・Undo／Redoと、一時ファイルの解放を検証し、障害解除後に再保存する。書込み用ハンドルのclose後、確定前に別のハンドルからDeleteFileW・MoveFileExWを試み、拒否されることも確認する。

失敗注入は実際の操作後に失敗結果を返す専用試験であり、実ディスク満杯や実デバイスのclose失敗はV06で扱う。ユーザーの画像・設定を使用せず、一時フォルダーで実行した。

Release全ターゲットをビルドし、最終変更後のWebP試験ターゲットも再ビルドした。WebP失敗・再試行、JPEG・一括出力、所有一時ファイル、可逆・非可逆保存、ファイル選択、入力、Exif向き、dpi、PNGと履歴を含む関連11件が合格した（24.63秒）。[実行ログ](regression.log)参照。既存のSelectionPanel・JPEG試験・ClipboardTestの警告は残る。

R11b2b-1のWebPは実装・自動確認済み。JPEG詳細プレビューとWICによるPNG／TIFF／BMP／GIF保存はR11b2b-2で進める。実ネットワーク・電源断・デバイス障害はV06で継続する。

# R11b2a 通常JPEG保存の所有ハンドル

2026-11-06、製品0.1。[ADR-0044](../../ADR.md#adr-0044)に従い、[WicImageIO::save](../../src/io/WicImageIO.cpp)のJPEG経路を[OwnedTemporaryFile](../../src/io/OwnedTemporaryFile.cpp)へ接続した。絶対保存先と同じフォルダーに一時ファイルを作り、既存のencodeJpegHandleへ所有ハンドルを借用させる。複製ライタのflush・closeと所有ハンドルのFlushFileBuffers後にReplaceExistingで確定する。

[JpegOwnedSaveTest](../../src/tests/JpegOwnedSaveTest.cpp)では8／16bit・透過・ICC・dpi付き画像を、既存のパス版JPEGエンコーダーとバイト照合した。保存先ロックによる実際の確定失敗、旧出力・入力画素の保持、未確定ファイルの解放、障害解除後の再試行も確認した。

専用の試験ターゲットでは既存のALDIBAS_BATCH_OUTPUT_TESTを用い、メモリ確保例外とJPEG書込み・flush・closeの失敗を注入する。各失敗で旧出力と一時ファイルの後始末を確認する。close失敗は実際のclose後にエラーを返す注入であり、デバイスの実障害はV06で扱う。

Release全ターゲットのビルドに成功した。初回の関連15件が合格（29.04秒）。ICC・dpiと失敗注入を追加した最終のJPEG試験2件も合格した（0.17秒）。[関連回帰](regression.log)・[最終JPEG試験](final-tests.log)参照。専用試験ターゲットの既存JPEGコードにワーニングC4996がある。

通常JPEG経路の保護を実装した。JPEG詳細プレビュー、WICストリームを使うPNG・TIFF・BMP・GIF、WebPはR11b2bへ残す。実ネットワーク・電源断・実デバイス障害はV06で継続する。

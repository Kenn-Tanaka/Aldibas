# R11b2b-2a WIC保存の所有ハンドル

2026-11-07、製品0.1。[ADR-0046](../../ADR.md#adr-0046)に従い、PNG／TIFF／BMP／GIFの保存を所有ハンドルに接続した。WICは複製ハンドルのIStreamへ出力し、TIFFの補正は同じストリームで読み書き・シークする。ライタのflushとclose、所有ハンドルのflush後に同じ実体を確定する。IStreamは本用途向けでClone・領域ロックには対応しない。

## 検証

Release全ターゲットをビルドし、[関連16試験](regression.log)が合格した（47.14秒）。TIFFの独立検証、PNG・GIF・BMPの往復、dpi、透明色、保存画面、JPEG・WebPと履歴を含む。

[WicOwnedSaveTest](../../src/tests/WicOwnedSaveTest.cpp)は4形式・8／16bitについて書込み・flush・closeに失敗を注入し、既存出力・画素・未保存状態・Undo／Redo・一時ファイルの解放を確認する。保存先の実際のロックによる確定失敗と再試行も確認した。失敗注入は操作後に失敗結果を返すもので、実ディスク満杯やデバイス障害を再現したものではない。[HandleStreamTest](../../src/tests/HandleStreamTest.cpp)は読書き・シーク・サイズ変更・所有と確定を確認する。

JPEG詳細プレビューはR11b2b-2b、実ネットワーク・電源断・デバイス障害はV06で継続する。

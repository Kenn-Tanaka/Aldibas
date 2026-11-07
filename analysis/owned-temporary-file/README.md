# R11b1 所有ハンドルによる設定・一括出力の確定

2026-11-06、製品0.1。[ADR-0043](../../ADR.md#adr-0043)で、設定保存と一括JPEGの所有権・確定処理を共通化した。[ADR-0026](../../ADR.md#adr-0026)の設定確定方式を置換し、設定の検証・既定値・保存成功後の採用を継承する。

## 実装

[OwnedTemporaryFile](../../src/io/OwnedTemporaryFile.cpp)はCREATE_NEWで作成したGENERIC_WRITE＋DELETEのハンドルを所有する。FILE_SHARE_READで開き、他のハンドルからの書込み・削除・renameを共有しない。未確定で破棄された場合はそのハンドルにFileDispositionInfoを指定して閉じる。パスを再取得して削除する処理をなくした。

確定は同じハンドルのFileRenameInfoで行う。呼出し側がReplaceExisting／PreserveExistingを明示し、最後の中止確認をrenameの直前に行う。成功後はpublishedを立て、二重確定を拒否する。書込み・flush・書込み用ハンドルのcloseは呼出し側で検査する。

- [設定保存](../../src/ui/AppSettings.cpp)は所有ハンドルを複製し、その複製へWriteFileする。flushとcloseを確認しても所有ハンドルは保持され、ReplaceExistingで確定する。設定v4を使い、関数が成功してからUIで候補を採用する。
- [一括JPEG](../../src/io/BatchExport.cpp)は従来の保護対象・出力計画・符号化・flushの検査を継続し、PreserveExistingで共通の確定へ委譲する。部分成功と中止境界も従来の方針を使う。

設定保存は最終の所有ハンドルを確定後にRAIIで閉じる。障害注入で検査するcloseは公開前の書込み用複製ハンドルで、最終の所有ハンドルとは役割が異なる。実デバイスのclose失敗や電源断はV06の検証として継続する。

## 検証

[OwnedTemporaryFileTest](../../src/tests/OwnedTemporaryFileTest.cpp)で次を確認する。

- 作成時の名前衝突で既存ファイルを保持し、未確定の自作ファイルは破棄時に削除する。
- 別ハンドルでの書込み、DeleteFileW、MoveFileExWによる差し替えを拒否する。
- ReplaceExistingの確定前後でVolumeSerialNumberとFileIndexが一致し、同じ実体のバイト列を公開する。
- PreserveExistingで、準備後に作られた競合先を上書きしない。
- 保存先ロックによる確定失敗後も元ファイルが残り、同じ所有ハンドルで再試行できる。
- 中止・二重確定・相対パスを拒否し、非置換の新規保存は成功する。

[SettingsSaveFailureTest](../../src/tests/SettingsSaveFailureTest.cpp)では、書込み用ハンドルを閉じて確定する直前にも、設定の一時ファイルの削除・書込み用再オープンが拒否されることを確認する。従来の一時名衝突、write／flush／close／確定失敗に加え、複製ハンドル取得後の例外も注入し、設定画面と保存処理の双方で保護を確認する。注入関数は製品に含めない。

Release全ターゲットがビルド成功。上記の新規試験、一括JPEGの5段階の失敗、途中中止・混在・8／16bit／透過のUI、設定I/O・設定画面・履歴・ガンマ・フォント・画像履歴を含む関連34件がすべて合格した（30.13秒）。[実行ログ](regression.log)参照。既存のJPEGプレビュー試験の変数隠蔽の警告は残る。

## 次の段階

R11b1の共通コアと設定・一括JPEGへの接続は実装・自動確認済み。R11b2では通常画像保存、JPEGプレビュー、WICストリームを所有ハンドルへ接続し、プレビューと保存に同じ生成物を使うことを確認する。通常画像保存の経路は現時点でパスによる確定を使用する。実ネットワーク・junction・電源断等はV06で受け入れる。

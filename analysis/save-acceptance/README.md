# V01a：JPEG／WebP保存の自動受け入れ

2026-11-06。P07後のロードマップ順序に従い、V01のうち自動化できる保存経路の試験を実装した。製品0.1を維持し、製品コード・保存方式・設定v4・配布EXEの内容は変更していない。[要件](../../REQUIREMENTS_DIBAS64.md)・[仕様](../../SPEC_DIBAS64.md)・[ロードマップ](../../ROADMAP_DIBAS64.md#v01a-automated)参照。

追記（2026-11-06）: 後続の[共通ファイル／背景色選択の自動確認](../save-file-workflow/README.md)と[Unsplash自然写真1枚の予備評価](../natural-save/README.md)も実施した。本書の残件はV01a記録時の範囲として読み、最新の残件はロードマップと後続記録を参照する。

## 範囲と方法

[ネイティブ試験](../../src/tests/SaveAcceptanceTest.cpp)は、既存のテスト用アクセスを使って既知の保存先と原本を準備し、本番`MainFrame::save(false,true)`で実JPEG／WebP画面を開く。画面のコントロールを操作してキャンセル／保存し、通常保存はメニューコマンド105で実行する。名前を付けて保存の共通ファイル選択を通す試験ではない。

8／16bit×JPEG／WebP×6設定＝24条件を検証する。各条件でキャンセル1回、詳細保存1回、通常保存1回を実行する。半透明を持つJPEGの通常保存でも圧縮確認画面を通す。

- JPEG：4:4:4／4:2:2／4:2:0×通常／progressive。品質は通常91・progressive37、背景RGB=(23,75,131)。表示された容量と一時JPEGのサイズ、表示用復号画像と一時ファイルの復号、保存後のファイルとプレビューのバイト一致を確認する。1:1表示切替も確認する。
- WebP：非可逆の品質15・method0、90・method6、0／100・method4、可逆の品質35・method0、90・method6。UI設定からの出力と同じオプションの直接符号化をバイト照合する。圧縮効率はビットストリームから一意には逆算できないため、この照合で確認する。
- キャンセルは既存出力と文書別設定を保持する。保存成功は設定を文書へ採用し、通常保存でも同じバイト列を出力する。画素・深度・アルファ・ICC・dpi・Undo／Redoを保持し、成功時だけ保存済みになることを確認する。
- 完了後に圧縮プレビューJPEG・一時出力の残留がないことを確認する。

[Python試験](../../src/tests/save_acceptance.py)をCTest `save_acceptance`へ登録した。Pillowで実出力を独立復号し、寸法・ICC・Exif密度・アルファ、可逆WebPでは完全透明RGBを含む全画素、JPEGではサンプリング・progressive・品質に対応する量子化表を確認する。製品同梱のIJG 9fはchroma DCの基底値16、Pillow側の通常値は17であるため、その既知の差を参照側へ明示した。根拠は同梱`vendor/jpeg-9f/jcparam.c`。製品の設定不反映として扱わない。

密度の元指定は300×150dpiだが、入力PNGはpixels-per-meterの整数へ量子化される。出力Exifはその読込み後の密度を保持する。理想値300／150への一律0.01dpi比較ではなく、参照PNGの実密度と0.001dpi以内で照合する。

## 固定素材と事前の品質ゲート

自作128×96の滑らかな符号化RGB、alpha=0／128／255、sRGB ICC、300×150dpiを使用する。16bit RGBの下位8bitも変化させ、単なる8bit値の複製にしない。WebPは上位8bitの参照、JPEGは原本深度で背景へ合成した8bit参照と比較する。背景合成は既存の`jpegPixel`を共用するため、合成式そのものの独立検証は既存`bmp_jpeg`の試験に依存する。保存結果の復号はPillow側のコーデックで行う。

PSNRはMAX=255、RGB全成分のMSEから算出する。WebPでは完全透明のRGBを誤差平均から外し、Aと可逆時の隠れたRGBは別に厳密照合する。JPEGは背景合成後の全画面を評価する。同一画像は数値をnull（誤差0）とする。試験作成時にJPEG品質37以上は25dB以上、WebP品質0は18dB・15は22dB・90／100は30dB以上という固定素材用のゲートを設定した。画質目標を測定後に緩めていない。SSIMは今回の受け入れには用いない。

[24条件の計測値](results.json)を保存した。8bitのJPEGは42.25～50.92dB、WebP非可逆は35.72～49.20dB、可逆はRGB／Aが完全一致。これらは小さな滑らかな合成画像での確認であり、自然写真・強い色境界・細かいテクスチャ・任意ICC・巨大画像の画質保証ではない。品質・圧縮効率・ファイルサイズがすべての画像で単調になることも要求しない。

## 検証と残件

Release全ターゲットのビルド成功。登録済みの関連7試験が全件合格（16.90秒、[ログ](regression.log)）。その後、16bit RGBの下位ビットを変化させて素材を補強し、専用試験を再合格した（[最終確認](final.log)）。[24条件の結果](results.json)も補強後の値である。製品コードの変更がないため、前回の通常回帰164件・Hampel性能32条件を全て再実行せず、今回の保存試験と関連するJPEG・WebP・密度・設定・一括保存を確認した。

配布EXE2本とビルド出力の一致、FileVersion／ProductVersion=0.1を[照合](binaries.json)した。各4,148,224バイト、SHA-256 `2CD3EF4D7C82DE0F80ECD5865DB2F0958C4FDD32C07F7493B569B5A63FE836F6`。本作業による配布EXEの差替えは不要。

既存ADR-0006の世代付き圧縮プレビュー、ADR-0010の保存先保護、ADR-0026の設定方針を適用する。設計判断を変更していないため、新規ADRや作業ログだけの追記は行わない。

V01bとして共通ファイル選択と背景色選択ダイアログ・実キー／マウス、自然写真でのWebP非可逆画質の出荷判定を残す。プレビューの古い世代と無効入力は既存`jpeg_preview`、保存失敗は既存`webp_save_failure`等の確認と合わせて読む。V02～V06、実高DPI・ネットワーク・実資源枯渇も今回の合格に含めない。

```powershell
cmake --build $buildDir --config Release -- /m:1 /nr:false /v:quiet
ctest --test-dir $buildDir -C Release -R '^(save_acceptance|jpeg_preview|bmp_jpeg|webp_save_failure|resolution_metadata|batch_export_mixed_ui|app_settings_core)$' --output-on-failure
python src/tests/save_acceptance.py "$buildDir/Release/save_acceptance_test.exe"
```

Python／Pillowと書込み可能なTEMPが必要。試験は専用TEMP配下で実行し、終了後に自作ファイルだけを削除する。

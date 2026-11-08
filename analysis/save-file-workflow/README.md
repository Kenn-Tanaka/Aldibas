# V01b1：共通ファイル選択・背景色選択の保存試験

2026-11-06。V01aに続き、実際の共通ダイアログを通る保存経路を自動試験へ追加した。製品コード・EXE・設定形式は変更せず、製品0.1を維持する。[V01a](../save-acceptance/README.md)と[自然写真の追加評価](../natural-save/README.md)も参照する。

[ネイティブ試験](../../src/tests/SaveFileWorkflowTest.cpp)をメニュー106「パラメータを変更して保存」と107「名前を付けて保存」で開始する。テスト用アクセスは画像・履歴の準備と状態照合だけに使い、保存処理の直接呼出しやファイル選択の差替えは行わない。

8／16bit×JPEG／WebPの4条件で、次の順序を確認する。

1. 共通保存ダイアログを開き、キャンセルする。原本・保存先・設定・未保存状態・Undo／Redoを保つ。
2. ファイル種別と、日本語・空白を含む新しい保存先を共通ダイアログに入力して確定する。次の詳細設定をキャンセルし、新規出力が作られず元文書が保たれることを確認する。
3. JPEGでは実際のChooseColor画面へRGBを入力してキャンセルし、白背景を保持する。
4. 再び共通保存ダイアログを通し、JPEG品質73・4:4:4・progressiveと、ChooseColorで背景RGB=(220,33,90)を確定する。最新プレビューが生成された後で保存し、プレビューと実ファイルのバイト一致を確認する。WebPは可逆・品質77・圧縮効率6を採用し、同じオプションによる出力とバイト照合する。
5. 保存成功時だけ新しい保存先・設定・保存済み状態となり、原本・ICC・dpi・深度・透過・Undo／Redoと入力ファイルを保つ。続く通常の「名前を付けて保存」をキャンセルしても採用済み設定を保つ。

[Python試験](../../src/tests/save_file_workflow.py)はPillowで実出力を復号し、ICC・密度・寸法、JPEGのサンプリングとprogressive、透明部分の背景色、可逆WebPの隠れたRGBを含む全画素を照合する。評価画像は自作64×48、透明・半透明・不透明、16bit RGBの下位8bitも変化する。JPEG合成参照の生成式自体は既存の`jpegPixel`を共用するため、式の独立性は既存`bmp_jpeg`を合わせて確認する。

Windowsの現在のGetSaveFileNameはDirectUIを使うため、従来の`CDM_*`による入力操作をこの環境では使用できなかった。試験は実際に存在するWin32 Edit／ComboBoxとボタンを操作し、受け取った保存先と出力の一致まで検証する。異なるWindows版でダイアログ構成が変わった場合、試験側が明示的に失敗する。製品のダイアログを独自実装へ置き換えていない。

操作はWin32メッセージによる自動化であり、実マウス・キーボード・IME・高DPIの受け入れを代替しない。[4条件の結果](results.json)と関連試験の[ログ](regression.log)を保存する。製品側の不具合はこの確認では見つかっていない。ADR-0006／0010／0026の既存方針を適用し、新しい設計判断やADRは追加していない。

Release全ターゲットのビルドと関連6試験が全件合格した（22.13秒）。製品コードに変更がないため、全通常回帰・全性能試験は再実行せず、今回の画面経路と既存の保存関連を確認した。[EXE照合](binaries.json)では配布2本とビルド出力が同一、各4,148,224バイト・FileVersion／ProductVersion=0.1で、前回から内容を変更していない。

自然写真の追加比較は[別記録](../natural-save/README.md)に残す。V01の最終出荷判定は、複数の素材・実入力・基準PCでの受け入れが残るため完了扱いにしない。

```powershell
cmake --build $buildDir --config Release -- /m:1 /nr:false /v:quiet
ctest --test-dir $buildDir -C Release -R '^(save_file_workflow|save_acceptance|jpeg_preview|bmp_jpeg|webp_save_failure|resolution_metadata)$' --output-on-failure
```

Python／Pillowと書込み可能なTEMPが必要。試験データは専用TEMPに作成し、試験後に解放する。ユーザーの既存画像や設定を変更しない。
# BMP別名保存画面の検証（2026-11-08追記）

非sRGB ICCの画面操作（2026-11-08）: 線形RGBの合成ICCを持つ8／16bit・不透明／透過画像を編集し、BMP別名保存画面のキャンセル後に原本ファイル・画素・ICC・dpi・保存先・Undo／Redoを保持して再度保存できることを確認した。編集後のPNGを独立復号し、RGBを8bitに換算したうえでLittleCMSの相対測色sRGB変換とBMPの全画素を比較した。RGBは各成分±4、透過は8bit換算±1を許容し、透明画素のRGBも対象とした。`save_file_workflow`、`bmp_jpeg`、`gif_color`、`wic_owned_save`の4試験が合格（24.17秒、[ログ](bmp-icc-ui-regression.log)）。単一の合成ICCを使った自動検証であり、全ICCの厳密な一致、実素材・実キー・実機故障を保証しない。製品コードや設計判断の変更はなく、ADRの追加・変更はない。

不透明画像の追加検証: 8／16bitの不透明PNGについても、編集・Undo後の保存画面キャンセル、文書状態・原本・履歴の維持、別名保存を実際の画面経由で自動確認した。出力は24bit BMPであり、独立復号した編集後PNGの全RGBと照合した。16bitからの換算には最近傍値±1を許容する。透過条件も併せて`save_file_workflow`、`wic_owned_save`、`bmp_jpeg`、`resolution_metadata`の4件が合格（19.52秒、[ログ](bmp-opaque-ui-regression.log)）。ICCなしの試験画像であり、非sRGB ICCを含む画面操作・実キー・実機故障時保護は残る。製品コード・設計方針の変更はなくADRの追加・変更はない。

8／16bitの透過PNGを開いて左右反転・上下反転・Undoし、共通の「名前を付けて保存」をキャンセルした後、BMPへ別名保存する実際の画面操作を自動試験へ追加した。キャンセル後は出力が存在せず、原本ファイルのバイト、画像・深度・ICC・dpi、保存先・未保存状態、Undo／Redoを維持する。保存成功後も文書画素と履歴・原本ファイルを保持し、新しい保存先になることを確認した。

編集後の原本をPNGとして取得し、試験側でPNGとBMPをそれぞれ独立に復号して全RGBAを比較した。16bitから8bitへの換算は最近傍値±1を許容し、完全透明画素のRGBも対象とした。`save_file_workflow`、`wic_owned_save`、`bmp_jpeg`、`resolution_metadata`の4件が合格（17.78秒、[ログ](bmp-ui-regression.log)）。今回の画面操作は透過原本・ICCなしの自動操作であり、不透明原本、非sRGB ICC、実キーボード・実機の画面操作や実ディスク満杯の検証ではない。製品コード・設計判断の変更はなく、ADRの追加・変更はない。

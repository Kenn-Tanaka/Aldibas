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

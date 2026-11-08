# 回帰失敗の原因調査（2026-11-07）

現在の同じRelease実行ファイル5本を、ソース変更・再ビルドなしでサンドボックス内と制限外から連続実行した。内側は5件すべて失敗、制限外は5件すべて合格した。ログは[sandbox-comparison.log](sandbox-comparison.log)と[unrestricted-comparison.log](unrestricted-comparison.log)。

| 試験 | 今回再現した失敗 | 実装から特定した箇所 |
| --- | --- | --- |
| monitor_profile_changes | create isolated test registry key: error=5 | ProfileRegistryFixtureによる試験用レジストリ作成。監視結果の検証より前 |
| clipboard_formats | window station unavailable: error=5 | CreateWindowStationW／SetProcessWindowStation。画像交換より前 |
| filter_workflow_8_0 | 一時ファイルを確定できません、0x80070005 | WicImageIO保存→OwnedTemporaryFile::publishのSetFileInformationByHandle(FileRenameInfo)。試験入力のPNG保存段階で停止し、画面操作まで進まない |
| save_conflict | 同上 | 試験画像の保存時に同じ所有一時ファイル確定が拒否される。今回はハードリンク作成失敗まで進まない |
| settings_transaction | 同上 | 初期設定ファイルの保存で確定が拒否される。今回は以前のworker failedより前に停止 |

Windowsエラー5はアクセス拒否、0x80070005はそのHRESULT表現。これら5件の今回の失敗は制限環境に依存したアクセス拒否で、画素比較・色調整・競合制御のアサーション失敗ではない。特にフィルタ画面の失敗は、フィルタ処理自体の不一致ではなく試験準備の保存失敗だった。

同じバイナリを使った比較だが、セキュリティトークン、TEMPの場所・ACLなどは実行環境とともに変わる。どのサンドボックス内部規則が拒否したかまでは特定していない。過去のハードリンク失敗、worker failedの内部例外をこの再現だけから同一原因と断定しない。

## 残る証拠と対応

過去の「278件中19件失敗」の全19件を対応付ける元ログは今回の調査で特定できなかった。したがって、19件すべてが環境原因だったとは結論しない。後続の全体回帰では試験名・終了コード・標準エラーを保存し、失敗一覧を固定して個別に追跡する。

出荷判定には必要なWindows権限のある試験環境を使い、隔離Window Stationと専用レジストリ・一時ファイルで利用者の状態を保護する。制限内の権限拒否を製品不具合と混同しない一方、単にスキップして合格扱いにもしない。所有一時ファイルの保護方式を弱める修正は、この調査からは必要と認められない。

製品コードは変更していない。全体回帰・実機受け入れは未完了で、バージョンは0.1を維持する。

## 通常回帰の再実行（2026-11-08追記）

Releaseの`aldibas_test_binaries`を再ビルドし、サンドボックス制限外で現行の通常回帰を実行した。開始は2026-11-07 23:57:57、終了は2026-11-08 00:02頃（日本時間）。**217件合格、失敗0件、スキップ0件、実時間248.99秒**。CTestの終了コードは0で、JUnitの集計とも一致した。

- [全実行ログ](full-regression.log)
- [試験名・所要時間・出力を含むJUnit結果](full-regression.xml)
- 実行条件: `ctest --test-dir <Aldibas-build-avif> -C Release -LE performance --output-on-failure -O <full-regression.log> --output-junit <full-regression.xml>`
- 現在の登録354件のうち、`performance`ラベルの137件を除いた217件を対象とした。除外数は`ctest -C Release -N -L performance`でも確認した。以前の278件と同じ集合を再実行したとは扱わない。

今回の通常回帰には設定トランザクション、保存競合、クリップボード、モニターICC、フィルタUI、形式別入出力、試験登録監査を含む。現行ビルド・この実行環境では通常回帰の失敗は再現しなかった。過去の19件の対応一覧がないため、その全件の歴史的原因を確定したものではない。製品の保護方式を弱める変更や、試験をスキップする変更は行っていない。

性能137件の一括再実行、V01～V06の残る受け入れ（外部アプリとの交換、実モニター・GPU・故障時保護、自然画像の出荷画質等）は別途必要。過去の個別性能試験の合格記録は維持するが、今回の通常回帰の合格に含めない。製品コード・設計判断の変更はなく、ADRの追加は不要。全検証完了の条件を満たさないため、製品バージョンは0.1を維持する。

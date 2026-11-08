# 純粋画像演算ターゲットの分離（R16d）

実施日: 2026-11-07

## 変更

近傍統計、Hampel判定、Savitzky–Golayカーネルと演算子を`aldibas_algorithms`静的ライブラリへまとめ、`aldibas_image`がリンクする構成にした。フィルタ画像全体、文書、IO、UIは従来の`aldibas_image`／`aldibas_ui`側に残し、製品動作と統合試験経路を維持する。

`algorithm_core_test`はアルゴリズムターゲットのみをリンクする。中央値、画像端での近傍クランプ、透明画素の除外、Hampelの外れ値置換、SG平滑化係数和と微分係数和、勾配演算子の対構成を確認する。この試験名は出荷用必須CTest一覧にも追加した。

この分離はWindows画像API・コーデックへのリンク依存を除くもの。トップレベルCMakeは引き続きWindows／MSVCを要求し、別OSでの構成・ビルド可能性を意味しない。

## 検証

- Releaseの製品と全試験EXEを`aldibas_test_binaries`で再ビルド: 成功。
- `algorithm_core`: 合格（0.04秒）。
- `release_test_inventory`: 合格（0.04秒）。必須試験354件、登録354件、欠落なしを確認。
- 既存統合試験`hampel`／`sg_filter`: 2件合格（合計0.11秒）。
- `dumpbin /DEPENDENTS algorithm_core_test.exe`: KERNEL32.dllのみ。Windows画像API・WIC・コーデックDLLはなし。
- 製品実行ファイルは機能変更を含む最新Release成果物へ更新した。Release成果物と`Aldibas.exe`、`Aldibas-0.1-updated.exe`のSHA-256はすべて`01A4DE4478D741A66165828CFF2E636F03C79C090D653857EB95B6AA015D1430`。FileVersion／ProductVersionは0.1。
- `git diff --check`: 成功（CRLF変換に関する警告のみ）。

## 残件

Windows外のCMake構成・実ビルドは行っていない。PNG設定・色調整応答性試験にはMainFrame.cppの直接includeが残る。全回帰・性能・実機出荷受け入れは未完了で、製品バージョンは0.1を維持する。

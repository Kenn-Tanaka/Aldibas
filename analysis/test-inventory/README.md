# R16a 出荷試験登録の監査

2026-11-07、製品0.1。登録監査の実装・確認記録。

- `src/cmake/RequiredTests.txt`は353件の固定した必須名。既存351件と新規2件を含む。
- `ALDIBAS_RELEASE_TESTS=ON`で構成し、353件すべての登録を確認した。[登録レポート](registration.txt)。
- `release_test_inventory`と`test_inventory_selftest`の2試験が合格（0.47秒）。自己試験は一致、追加名、警告のみの欠落、出荷時の欠落、全件未登録、必須名重複、空リストを確認。
- Pythonは既存AVIFビルドの必須依存。PillowおよびPillowのAVIF機能の利用可否は構成時に確認し、欠落した必須名をレポートする。
- この結果は試験名の登録確認のみ。351件の画像・UI試験の合格、未実行の実機受け入れ、過去の失敗解消を意味しない。

## 使用方法

```powershell
cmake -S src -B <build> -DALDIBAS_RELEASE_TESTS=ON
cmake --build <build> --config Release --target aldibas_test_binaries
ctest --test-dir <build> -C Release --output-on-failure
```

一括ビルドにより静的UIライブラリを使用する試験EXEも更新する。CTestだけではソース変更を再ビルドしない。依存を変更した場合は構成からやり直す。性能の別実行は`ctest -L performance`と`ctest -LE performance`で対象名を列挙してから進める。

`aldibas_test_binaries`のReleaseビルドが成功した。製品と試験用EXEの再リンクを含む。コンパイラの既存警告は残る。今回の実行試験は登録監査と自己試験の2件に限定し、画像・UI試験全体は再実行していない。

# Gamma Ray Engine · Pages

В репозитории хранится исходный код сайта и оригинальные главы GRE. Сборка добавляет полное руководство Godot 4.8 и переводы из закреплённых ревизий upstream. Версии указаны в build.py. Лицензии и авторство описаны в gre/credits на обоих языках. При обновлении ревизий проверьте исправления разметки русского перевода и ссылки на исходники.

## Публикация

Только вручную из main. В Settings → Pages выберите GitHub Actions. В Actions → Gamma Ray documentation → Run workflow выберите main. Публикуется только результат сборки из .build/gre-docs/site. Изменения кода или документации сами по себе не запускают публикацию.

## Local preview

Use Python 3.12 with Git in the repository root. The build uses no private assets, engine binaries, submodules or game data. Only the generated site is uploaded. WebM examples are remuxed as video only. English and Russian use the same relative document paths. Missing translations retain the English source.

```sh
python manual/sources.py
python -m pip install -r .build/gre-docs/src/requirements.txt imageio-ffmpeg==0.6.0
python manual/build.py en
python manual/build.py ru
python manual/build.py finish
python -m http.server 8000 --bind 127.0.0.1 --directory .build/gre-docs/site
```

Open http://127.0.0.1:8000/ locally. A manual workflow run requires Pages to be available for this repository. The action does not change repository visibility or create a second repository.

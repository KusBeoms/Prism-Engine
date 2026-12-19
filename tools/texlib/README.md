# 재질 라이브러리 도구

에디터의 `재질 라이브러리` 패널(명령 `texlib.*`)이 쓰는 Hugging Face 데이터셋
[kusbeoms/prism-material-library](https://huggingface.co/datasets/kusbeoms/prism-material-library)를 다듬는 도구다.

## 미리보기 만들기 (`make_previews.py`)

재질마다 바탕색 그림에서 256픽셀 JPG를 만들어 데이터셋의 `previews/<id>.jpg`로 올린다.
이 그림이 없으면 에디터는 1K 바탕색 그림(재질 하나에 0.3–1 MB)을 미리보기로 받는다.

Windows 11 PowerShell:

```powershell
winget install Python.Python.3.12          # Python이 없을 때만
py -m pip install --upgrade huggingface_hub pillow
hf auth login                              # https://huggingface.co/settings/tokens 에서 만든 write 토큰을 붙여 넣는다
# hf 명령을 못 찾으면:  py -c "from huggingface_hub import login; login()"
cd prism-engine
py tools\texlib\make_previews.py
```

- 바탕색 그림 873장(약 600 MB)을 Hugging Face 캐시(`%USERPROFILE%\.cache\huggingface`)에 받고, 미리보기는 `texlib-previews\previews\`에 만든다.
- `--dry-run`이면 만들기만 하고 올리지 않는다. 다시 돌리면 이미 올린 것은 건너뛴다(`--force`로 다시 만든다).
- 미리보기는 CC0 재질 그림에서 직접 만든다. Poly Haven 사이트의 썸네일·렌더는 CC0가 아니라서 쓰지 않는다.

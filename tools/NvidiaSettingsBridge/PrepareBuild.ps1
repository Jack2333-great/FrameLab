param([string]$Python='python')
$ErrorActionPreference='Stop'
$project=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$venv=Join-Path $project 'build/Tooling/nvidia-cache-venv'
& $Python -m venv $venv
if($LASTEXITCODE){throw 'Python venv creation failed'}
$runtime=Join-Path $venv 'Scripts/python.exe'
& $runtime -m pip install 'PyInstaller==6.16.0' 'python-snappy==0.7.3' 'zstd==1.5.7.2' 'cramjam==2.14.0'
if($LASTEXITCODE){throw 'Bridge dependency installation failed'}
# 上游遗留依赖声明要求旧版 snappy；本项目使用经过缓存读回验证的 Windows wheel。
& $runtime -m pip install --no-deps 'dfindexeddb==20260210'
if($LASTEXITCODE){throw 'dfindexeddb installation failed'}
& $runtime -m unittest discover -s $PSScriptRoot -p 'test_reader.py'
if($LASTEXITCODE){throw 'Bridge parser verification failed'}

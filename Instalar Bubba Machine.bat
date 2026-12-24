@echo off
title Instalador de Bubba Machine
cd /d "%~dp0"
echo Conecta el FM-1 por USB, prendelo y cierra REAPER.
echo Deja esta ventana abierta mientras instalas.
py -3 tools\fm1\servir.py --puerto 8766
pause

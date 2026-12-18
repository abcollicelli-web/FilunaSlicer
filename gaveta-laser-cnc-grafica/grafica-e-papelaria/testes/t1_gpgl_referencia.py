# T1: transcrição dos comandos GPGL que o inkscape-silhouette (GPLv2, só estudo) manda para uma Cameo 4
# num trabalho de imprimir e cortar com marcas. Não reaproveitar este código no Filuna.
import sys, io
sys.path.insert(0, '/estudo/fontes/inkscape-silhouette')
from silhouette.Graphtec import SilhouetteCameo
out = open('/estudo/saida/t1-cameo4.cmd', 'wb')
d = SilhouetteCameo(log=io.StringIO(), cmdfile=out, inc_queries=True, dry_run=True, force_hardware='Silhouette_Cameo4')
d.setup(media=113, speed=5, pressure=10, toolholder=1)
quadrado = [[(30,40),(60,40),(60,70),(30,70),(30,40)]]
r = d.plot(pathlist=quadrado, mediawidth=210, mediaheight=297, regmark=True, regsearch=True,
           regwidth=180, reglength=250, regoriginx=15, regoriginy=20)
out.close()
print('bbox', r)

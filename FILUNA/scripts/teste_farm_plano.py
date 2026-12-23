"""Farm: o plano do programa (farm-plano.js) e o do site (farm_plano.py) têm que dar o mesmo resultado em 600 pedidos
sorteados, nenhuma cor parada sem orientação e nenhum conjunto maior que a mesa. Uso: python3 FILUNA/scripts/teste_farm_plano.py"""
import sys,json,random,subprocess,copy
R=str(__import__('pathlib').Path(__file__).resolve().parents[2])+'/resources/web/filuna/';sys.path.insert(0,R+'farm-py')
from farmapp import farm_plano as P
import tempfile;T=tempfile.mkdtemp()
random.seed(7);casos=[]
CO=['#FF0000','#00A000','#0000FF','#FFFFFF']
for k in range(600):
    pecas=[{'id':f'p{i}','nome':f'Peca {i}','arquivo':f'a{i%2}.stl','x':random.choice([20,60,120,190,300]),'y':random.choice([20,60,120,190]),'z':random.choice([10,50,220]),'volume_mm3':random.randint(500,90000),'copias':random.randint(1,4),'cores':random.sample(CO,random.choice([0,1,1,1,2])),'cor':random.choice(CO+[None])} for i in range(random.randint(1,4))]
    bob=[{'id':f'b{i}','numero':i,'material':random.choice(['PLA','PLA','PETG']),'cor_hex':random.choice(CO),'cor_nome':'c','restante_g':random.choice([5,60,900,0]),'reservado_g':random.choice([0,0,40]),'preco_kg':random.choice([None,90,140])} for i in range(6)]
    imps=[]
    for i in range(random.randint(0,4)):
        ss=[]
        for s in range(random.choice([1,1,4])):
            b=random.choice(bob);ss.append({'posicao':s+1,'material':b['material'],'cor_hex':b['cor_hex'],'cor_nome':b['cor_nome'],'bobina_id':b['id']})
        m=random.choice([(180,180,180),(256,256,256),(350,350,350)])
        imps.append({'id':f'i{i}','nome':f'Imp {i}','mesa_w':m[0],'mesa_d':m[1],'mesa_h':m[2],'multicor':'ams' if len(ss)>1 else None,'slots':ss,'estado':random.choice(['livre','imprimindo']),'carga_s':random.choice([0,3600])})
    r={'material':'PLA','conjuntos':random.randint(1,6),'modo_cores':random.choice(['juntas','separadas']),'prioridade':random.choice(['prazo','filamento','menos'])}
    fat={a:{'tempo_s':random.randint(600,9000),'gramas':random.randint(5,300),'altura_camada':.2} for a in('a0.stl','a1.stl')}
    casos.append([pecas,r,imps,bob,fat])
py=[P.planejar(*copy.deepcopy(c)) for c in casos]
json.dump(casos,open(T+'/c.json','w'))
js=json.loads(subprocess.run(['node','-e','global.window=global;const fs=require("fs"),vm=require("vm");vm.runInThisContext(fs.readFileSync(process.argv[1],"utf8"));const c=JSON.parse(fs.readFileSync(process.argv[2]+"/c.json"));fs.writeFileSync(process.argv[2]+"/j.json",JSON.stringify(c.map(a=>FarmPlano.planejar(a[0],a[1],a[2],a[3],a[4],{}, {}, {}))))',R+'farm-plano.js',T],capture_output=True,text=True).stdout or open(T+'/j.json').read())
def norm(x):
    if isinstance(x,float) and x==int(x):return int(x)
    if isinstance(x,dict):return{k:norm(v) for k,v in x.items()}
    if isinstance(x,list):return[norm(v) for v in x]
    return x
dif=[i for i,(a,b) in enumerate(zip(py,js)) if norm(json.loads(json.dumps(a)))!=norm(b)]
print('casos',len(py),'diferentes',len(dif))
for i in dif[:2]:
    a,b=norm(json.loads(json.dumps(py[i]))),norm(js[i])
    for k in a:
        if a[k]!=b.get(k):print(i,k,json.dumps(a[k],ensure_ascii=False)[:400],'\n  JS',json.dumps(b.get(k),ensure_ascii=False)[:400])
# invariantes
orf=0;grande=0
for c,p in zip(casos,py):
    if any(m['bloqueio']=='falta_cor' and m['cor'] for m in p['mesas']) and not any(x['tipo']=='falta_cor' for x in p['correcoes']):orf+=1
    if p['modo']=='juntas':
        for m in p['mesas']:
            i=next((x for x in c[2] if x['id']==m['impressora_id']),None)
            if i:
                ar=sum((q['x'])*(q['y'])*q['copias'] for q in c[0])*m['quantidade']
                if ar>i['mesa_w']*i['mesa_d']:grande+=1
print('mesa parada sem orientação',orf,'| conjunto maior que a mesa',grande)
sys.exit(1 if dif or orf or grande else 0)

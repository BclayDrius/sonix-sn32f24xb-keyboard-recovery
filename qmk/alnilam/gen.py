import json, sys, os
out = sys.argv[1]
os.makedirs(out + "/keymaps/default", exist_ok=True)

# (row, col, keycode, fnkeycode, x, y, w, h, led)  led: None = no LED (duplicate/unused cell), else flags (4 key, 1 mod)
K = []
def k(r, c, kc, x, y, w=1, h=1, led=4, fn="_______"):
    K.append(dict(r=r, c=c, kc=kc, x=x, y=y, w=w, h=h, led=led, fn=fn))

# ---- row 0 (matrix row 0 = P2.15) -- F row verified in stock map, Esc dup in stock
k(0,0,"KC_ESC",0,0,led=1,fn="QK_BOOT")
for i,(kc,x) in enumerate([("KC_F1",2),("KC_F2",3),("KC_F3",4),("KC_F4",5),("KC_F5",6.5),("KC_F6",7.5),("KC_F7",8.5),("KC_F8",9.5),("KC_F9",11),("KC_F10",12),("KC_F11",13),("KC_F12",14)]):
    fn = {"KC_F1":"KC_MSEL","KC_F2":"KC_VOLD","KC_F3":"KC_VOLU","KC_F4":"KC_MUTE","KC_F5":"KC_MSTP","KC_F6":"KC_MPRV","KC_F7":"KC_MPLY","KC_F8":"KC_MNXT","KC_F9":"KC_MAIL","KC_F10":"KC_WHOM","KC_F11":"KC_CALC","KC_F12":"RM_TOGG"}[kc]
    k(0,i+1,kc,x,0,fn=fn)
# nav cluster columns 14-16: positions GUESSED from K582 layout (stock map is empty there)
k(0,14,"KC_PSCR",15.25,0); k(0,15,"KC_SCRL",16.25,0); k(0,16,"KC_PAUS",17.25,0)
# ---- row 1
r1 = ["KC_GRV","KC_1","KC_2","KC_3","KC_4","KC_5","KC_6","KC_7","KC_8","KC_9","KC_0","KC_MINS","KC_EQL"]
for c,kc in enumerate(r1): k(1,c,kc,c,1.5)
k(1,13,"KC_BSPC",13,1.5,w=2,led=1)
k(1,14,"KC_INS",15.25,1.5); k(1,15,"KC_HOME",16.25,1.5); k(1,16,"KC_PGUP",17.25,1.5)
for c,kc,x in [(17,"KC_NUM",18.5),(18,"KC_PSLS",19.5),(19,"KC_PAST",20.5),(20,"KC_PMNS",21.5)]: k(1,c,kc,x,1.5)
# ---- row 2
r2 = ["KC_TAB","KC_Q","KC_W","KC_E","KC_R","KC_T","KC_Y","KC_U","KC_I","KC_O","KC_P","KC_LBRC","KC_RBRC"]
k(2,0,r2[0],0,2.5,w=1.5,led=1)
for c in range(1,13): k(2,c,r2[c],c+0.5,2.5)
k(2,13,"KC_BSLS",13.5,2.5,w=1.5)
k(2,14,"KC_DEL",15.25,2.5); k(2,15,"KC_END",16.25,2.5); k(2,16,"KC_PGDN",17.25,2.5)
for c,kc,x in [(17,"KC_P7",18.5),(18,"KC_P8",19.5),(19,"KC_P9",20.5)]: k(2,c,kc,x,2.5)
k(2,20,"KC_PPLS",21.5,2.5,h=2)
# ---- row 3
r3 = ["KC_CAPS","KC_A","KC_S","KC_D","KC_F","KC_G","KC_H","KC_J","KC_K","KC_L","KC_SCLN","KC_QUOT","KC_NUHS"]
k(3,0,r3[0],0,3.5,w=1.75,led=1)
for c in range(1,12): k(3,c,r3[c],c+0.75,3.5)
k(3,12,"KC_NUHS",12.75,3.5)
k(3,13,"KC_ENT",13.75,3.5,w=1.25,led=1)
for c,kc,x in [(17,"KC_P4",18.5),(18,"KC_P5",19.5),(19,"KC_P6",20.5)]: k(3,c,kc,x,3.5)
k(3,20,"KC_PPLS",21.5,3.5,led=None)   # stock map has '+' in both cells (tall key)
# ---- row 4
r4 = [None,"KC_NUBS","KC_Z","KC_X","KC_C","KC_V","KC_B","KC_N","KC_M","KC_COMM","KC_DOT","KC_SLSH"]
k(4,0,"KC_LSFT",0,4.5,w=1.25,led=1)
k(4,1,"KC_NUBS",1.25,4.5)
for c in range(2,12): k(4,c,r4[c],c+0.25,4.5)
k(4,12,"KC_RSFT",12.25,4.5,w=2.75,led=1,fn="_______")
k(4,15,"KC_UP",16.25,4.5,fn="RM_VALU")
for c,kc,x in [(17,"KC_P1",18.5),(18,"KC_P2",19.5),(19,"KC_P3",20.5)]: k(4,c,kc,x,4.5)
k(4,20,"KC_PENT",21.5,4.5,h=2)
# ---- row 5
k(5,0,"KC_LCTL",0,5.5,w=1.25,led=1); k(5,1,"KC_LGUI",1.25,5.5,w=1.25,led=1,fn="GU_TOGG"); k(5,2,"KC_LALT",2.5,5.5,w=1.25,led=1)
k(5,6,"KC_SPC",3.75,5.5,w=6.25)
k(5,9,"KC_RALT",10,5.5,w=1.25,led=1)
k(5,13,"MO(1)",11.25,5.5,w=1.25,led=1)
k(5,10,"KC_APP",12.5,5.5,w=1.25,led=1)
k(5,11,"KC_RCTL",13.75,5.5,w=1.25,led=1)
k(5,14,"KC_LEFT",15.25,5.5,fn="RM_HUED"); k(5,15,"KC_DOWN",16.25,5.5,fn="RM_VALD"); k(5,16,"KC_RGHT",17.25,5.5,fn="RM_HUEU")
k(5,17,"KC_P0",18.5,5.5,w=2,led=None)       # stock map: '0' in cols 17 and 18 (2u key)
k(5,18,"KC_P0",19.5,5.5,led=4)
k(5,19,"KC_PDOT",20.5,5.5)
k(5,20,"KC_PENT",21.5,5.5,led=None)

# order keys row-major
K.sort(key=lambda d:(d['r'],d['c']))

leds=[]; ledidx=0
layout=[]
for d in K:
    e={"matrix":[d['r'],d['c']],"x":d['x'],"y":d['y']}
    if d['w']!=1: e["w"]=d['w']
    if d['h']!=1: e["h"]=d['h']
    layout.append(e)
rgb=[]
for d in K:
    if d['led'] is None: continue
    rgb.append({"matrix":[d['r'],d['c']],"flags":d['led'],"x":round(d['x']*10.2+ (d['w']-1)*5.1),"y":round(d['y']*11.6)})

info = {
 "keyboard_name":"VSG Alnilam",
 "manufacturer":"VSG",
 "url":"https://github.com/BclayDrius/sonix-sn32f24xb-keyboard-recovery",
 "maintainer":"local",
 "usb":{"vid":"0x0C45","pid":"0x8006","device_version":"1.0.0"},
 "features":{"bootmagic":True,"command":False,"console":False,"extrakey":True,"mousekey":False,"nkro":True,"rgb_matrix":True},
 "debounce":10,
 "development_board":"sn32f240b_shared_matrix",
 "diode_direction":"ROW2COL",
 "matrix_pins":{
   "cols":["A8","A9","A10","A11","A12","A13","A14","A15","B0","B1","B2","B3","B4","B5","B6","B7","B8","B9","B10","B11","B12"],
   "rows":["C15","D11","D10","D9","D8","D7"]},
 "indicators":{"num_lock":"B13","caps_lock":"B14","scroll_lock":"B15","on_state":0},
 "rgb_matrix":{"animations":{"solid_color":True},"driver":"sn32f2xx","layout":rgb,"sleep":True},
 "layouts":{"LAYOUT":{"layout":layout}}
}
json.dump(info,open(out+"/keyboard.json","w"),indent=2)

def row(keys,key):
    return ",".join(f"{d[key]:>10}" for d in keys)
base=",\n        ".join(", ".join(d['kc'] for d in K[i:i+12]) for i in range(0,len(K),12))
fn=",\n        ".join(", ".join(d['fn'] for d in K[i:i+12]) for i in range(0,len(K),12))
open(out+"/keymaps/default/keymap.c","w").write(f'''// Default keymap for the VSG Alnilam (ISO, 21 columns x 6 rows). Generated from the verified EK361W key map.
#include QMK_KEYBOARD_H

const uint16_t PROGMEM keymaps[][MATRIX_ROWS][MATRIX_COLS] = {{
    [0] = LAYOUT(
        {base}
    ),
    [1] = LAYOUT(
        {fn}
    )
}};
''')
print(len(K),"keys",len(rgb),"leds")

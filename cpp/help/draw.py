# python draw.py: makes the pictures of the radio help in their folders. Our own drawings; nothing is taken from the makers' manuals.
import os
from pen import *
H=os.path.dirname(os.path.abspath(__file__))
A,B,G='Icom IC-7300MKII','Icom IC-706MKII','Xiegu G90'
def out(r,n): return os.path.join(H,r,n)

# ---------------- Icom IC-7300MKII ----------------
def a_front():
    p=Pic(800,372); X=lambda x:(x-189)*1.29+54; Y=lambda y:(y-263)*1.29+46; W=1.29
    p.box(X(189),Y(263),537*W,211*W,12,BODY,INK,2)
    K=lambda x,y,w,h,t,s=7,**k: p.key(X(x)-w*W/2,Y(y)-h*W/2,w*W,h*W,t,s,**k)
    for y,t in [(287,'POWER'),(311,'TRANSMIT'),(335,'TUNER'),(357,'VOX/BK-IN')]: K(224,y,38,15,t,6.6)
    p.text(X(224),Y(374),'PHONES',6.5); p.jack(X(224),Y(389),10)
    p.text(X(224),Y(410),'MIC',6.5); p.circ(X(224),Y(438),23,(205,212,220)); p.circ(X(224),Y(438),17,WHITE)
    import math
    for i in range(7): a=math.pi/2+math.pi*2/8*(i+1); p.circ(X(224)+11*math.cos(a),Y(438)+11*math.sin(a),1.6,INK,None)
    p.circ(X(224),Y(438),1.6,INK,None)
    p.text(X(283),Y(277),'TWIN PBT',6.5); p.knob(X(283),Y(308),29,17)
    for x,y,t in [(267,348,'P.AMP/ATT'),(300,348,'NOTCH'),(267,366,'NB'),(300,366,'NR')]: K(x,y,31,14,t,5.8 if '/' in t else 7)
    p.text(X(283),Y(380),'AF / RF-SQL',6.5); p.knob(X(283),Y(411),31,16)
    p.box(X(254),Y(447),58*W,8*W,2,DARK); p.text(X(283),Y(461),'SD CARD',6)
    p.box(X(325),Y(268),241*W,193*W,8,(200,208,218)); p.box(X(334),Y(291),222*W,128*W,3,SCREEN)
    p.text(X(445),Y(345),'touch screen',15,CYAN); p.text(X(350),Y(279),'IC-7300MKII',8,INK,True,'lm')
    for x,t in [(356,'MENU'),(400,'FUNCTION'),(444,'M.SCOPE'),(488,'QUICK'),(532,'EXIT')]: K(x,451-11,40,16,t,6.6)
    p.text(X(585),Y(280),'MULTI',6.5); p.knob(X(585),Y(303),22,12); p.text(X(585),Y(327),'XFC',6.5); p.circ(X(585),Y(348),17,WHITE)
    p.circ(X(580),Y(384),4,GREEN); p.text(X(580),Y(374),'TX/RX',5.5)
    K(579,421,30,18,'AUTO\nTUNE',5.6); K(581,447,32,15,'SPEECH',6)
    for x,y,t in [(633,285,'RIT'),(666,285,'\u0394TX'),(699,285,'CLEAR'),(633,303,'SPLIT'),(666,303,'A/B'),(699,303,'V/M'),(633,322,'\u25bc'),(666,322,'\u25b2')]: K(x,y,30,13,t,6.6)
    p.circ(X(702),Y(326),15,WHITE); p.text(X(702),Y(326),'MPAD',6,INK,True)
    p.knob(X(655),Y(402),76,58,(70,82,98)); p.circ(X(655),Y(374),15,(110,122,138)); p.box(X(645),Y(463),20*W,6*W,2,GREY)
    n=p.num
    n(1,22,Y(287),(X(207),Y(287))); n(2,22,Y(311),(X(207),Y(311))); n(3,22,Y(335),(X(207),Y(335))); n(4,22,Y(357),(X(207),Y(357)))
    n(5,22,Y(389),(X(219),Y(389))); n(6,22,Y(438),(X(210),Y(438)))
    n(7,X(283),20,(X(283),Y(300))); n(8,X(316),20,(X(306),Y(343)))
    n(9,X(283),350,(X(283),Y(420))); n(10,X(306),350,(X(306),Y(450)))
    n(11,X(445),350,(X(356),Y(447)),(X(400),Y(447)),(X(444),Y(447)),(X(488),Y(447)),(X(532),Y(447)))
    n(12,X(445),20,(X(445),Y(320))); n(13,X(585),20,(X(585),Y(300))); n(14,X(560),350,(X(568),Y(426))); n(15,X(588),350,(X(584),Y(451)))
    n(16,X(612),20,(X(589),Y(343))); n(17,X(666),20,(X(633),Y(281)),(X(666),Y(281)),(X(699),Y(281)))
    n(18,776,Y(303),(X(706),Y(303))); n(19,776,Y(326),(X(707),Y(326))); n(20,X(622),350,(X(640),Y(323))); n(21,X(690),350,(X(675),Y(425))); n(22,X(655),350,(X(655),Y(466)))
    p.save(out(A,'front.png'))
def a_rear():
    p=Pic(800,356); X=lambda x:(x-183)*1.3+50; Y=lambda y:(y-228)*1.3+44
    p.box(X(183),Y(228),538*1.3,211*1.3,12,BODY,INK,2)
    import math
    p.box(X(277),Y(241),186*1.3,186*1.3,8,(205,212,220)); p.circ(X(369),Y(334),100,WHITE)
    for r in (84,66,48): p.circ(X(369),Y(334),r,None,GREY,1.2)
    p.circ(X(369),Y(334),24,GREY)
    p.text(X(369),Y(334),'fan',9,WHITE,True)
    p.box(X(213),Y(256),42*1.3,34*1.3,4,DARK); p.box(X(219),Y(263),14*1.3,20*1.3,2,RED); p.box(X(235),Y(263),14*1.3,20*1.3,2,INK); p.text(X(234),Y(248),'DC 13.8 V',7,INK,True)
    p.circ(X(221),Y(322),11,(230,214,150)); p.text(X(221),Y(306),'GND',7,INK,True); p.coax(X(230),Y(376),25); p.text(X(230),Y(404),'ANT',7.5,INK,True)
    for x in (487,531): p.coax(X(x),Y(290),14)
    p.text(X(509),Y(309),'RX-ANT (in and out)',7,INK,True); p.box(X(480),Y(241),62*1.3,14*1.3,3,DARK); p.text(X(511),Y(262),'TUNER',7,INK,True)
    p.jack(X(573),Y(285),13); p.text(X(573),Y(303),'ALC',7,INK,True); p.jack(X(609),Y(285),13); p.text(X(609),Y(303),'SEND',7,INK,True)
    p.jack(X(663),Y(285),18); p.text(X(663),Y(306),'KEY',7,INK,True)
    p.box(X(484),Y(361),197*1.3,66*1.3,8,(236,240,245)); p.box(X(490),Y(369),34*1.3,30*1.3,2,DARK); p.box(X(496),Y(375),22*1.3,12*1.3,1,(205,212,220)); p.text(X(507),Y(411),'LAN',7,INK,True)
    p.box(X(535),Y(368),13*1.3,37*1.3,3,DARK); p.text(X(541),Y(415),'HDMI',7,INK,True); p.box(X(561),Y(368),9*1.3,22*1.3,5,DARK); p.text(X(566),Y(399),'USB',7,INK,True)
    p.circ(X(609),Y(391),27,(205,212,220)); p.circ(X(609),Y(391),21,WHITE)
    for j,row in enumerate([4,4,4,1]):
        for i in range(row): p.circ(X(609)+(i-(row-1)/2)*8,Y(391)+9-j*7.5,1.9,INK,None)
    p.text(X(609),Y(419),'ACC',7,INK,True); p.jack(X(660),Y(379),11); p.text(X(660),Y(391.5),'EXT-SP',6,INK,True); p.jack(X(660),Y(406),11); p.text(X(660),Y(419),'REMOTE',6,INK,True)
    n=p.num
    n(1,20,Y(273),(X(217),Y(273))); n(2,20,Y(322),(X(214),Y(322))); n(3,20,Y(376),(X(220),Y(376)))
    n(4,X(511),20,(X(511),Y(248))); n(5,X(460),20,(X(487),Y(290)),(X(531),Y(290))); n(6,X(573),20,(X(573),Y(285))); n(7,X(609),20,(X(609),Y(285))); n(8,X(663),20,(X(663),Y(285)))
    n(9,X(507),338,(X(507),Y(394))); n(10,X(541),338,(X(541),Y(400))); n(11,X(568),338,(X(566),Y(385))); n(12,X(609),338,(X(609),Y(402))); n(13,780,Y(379),(X(664),Y(379))); n(14,780,Y(406),(X(664),Y(406)))
    p.save(out(A,'rear.png'))
def a_screen():
    p=Pic(800,390); p.lead=(64,150,226); x0,y0,w,h=150,46,500,300; p.box(x0,y0,w,h,6,SCREEN,INK,2)
    t=lambda x,y,s,sz=11,c=WHITE,b=False,at='lm': p.text(x0+x,y0+y,s,sz,c,b,at)
    p.box(x0+66,y0+10,92,34,5,(40,110,170),None); t(112,27,'USB',17,WHITE,True,'mm'); p.box(x0+8,y0+12,50,16,3,(90,98,110),None); t(33,20,'TUNE',9,WHITE,True,'mm'); p.box(x0+8,y0+32,50,16,3,RED,None); t(33,40,'TX',10,WHITE,True,'mm')
    p.line([(x0+168,y0+42),(x0+182,y0+14),(x0+206,y0+14),(x0+220,y0+42)],WHITE,1.5); p.box(x0+232,y0+10,46,34,5,(70,78,90),None); t(255,27,'FIL2',12,WHITE,True,'mm')
    t(300,20,'12:34',12); p.box(x0+434,y0+12,56,17,3,WHITE,None); t(462,20,'kHz',10,INK,True,'mm')
    t(52,82,'14.250.00',47,WHITE,True); t(300,95,'0',22,WHITE,True); p.box(x0+418,y0+46,72,18,3,ORANGE,None); t(454,55,'SPLIT',10,WHITE,True,'mm'); t(490,80,'VFO A',12,WHITE,True,'rm'); t(490,104,'RIT  \u0394TX',10,WHITE,False,'rm'); t(490,122,'+0.12',14,WHITE,True,'rm')
    t(12,122,'COMP   P.AMP1   AGC-M   MN   NB   NR',9.5,(180,190,200)); t(12,143,'S',10); 
    for i in range(46): p.box(x0+30+i*6,y0+138,4,10,0,(60,150,220) if i<20 else (50,60,74),None)
    p.d.rectangle(p._r(x0+4,y0+158,x0+w-4,y0+258),(8,14,24)); t(250,167,'SPECTRUM SCOPE   CENTER   \u00b125 kHz',9,CYAN,False,'mm')
    import random; r=random.Random(4); pts=[]
    for i in range(0,492,3):
        v=6+r.random()*5
        for c,a in ((120,30),(246,24),(330,36),(410,18)): v+=a*max(0,1-abs(i-c)/9)
        pts.append((x0+4+i,y0+212-v))
    p.line(pts,CYAN,1.2)
    for i in range(0,492,3):
        for j in range(12):
            v=r.random()*.35
            for c in (120,246,330,410): v+=max(0,1-abs(i-c)/8)*.8*(r.random()>.25)
            v=min(1,v); p.d.rectangle(p._r(x0+4+i,y0+216+j*3.5,x0+7+i,y0+219.5+j*3.5),(int(20+120*v),int(50+160*v),int(110+140*v)))
    p.line([(x0+250,y0+175),(x0+250,y0+258)],WHITE,1)
    for i,k in enumerate(['< 1 >','SPAN','HOLD','CENT/FIX','EXPD/SET']): p.box(x0+6+i*98.5,y0+264,94,30,4,(64,72,84),None); t(53+i*98.5,279,k,11,WHITE,True,'mm')
    L=lambda n,y,x,yy: p.num(n,118,y,(x0+x,y0+yy)); R=lambda n,y,x,yy: p.num(n,682,y,(x0+x,y0+yy)); T=lambda n,x,tx,ty: p.num(n,x0+x,20,(x0+tx,y0+ty))
    T(1,112,112,16); T(2,194,194,20); T(3,255,255,16); T(4,318,318,14); T(5,462,462,15)
    L(6,128,60,82); L(7,168,14,122); L(8,206,20,143); L(9,276,60,232); L(10,325,20,279)
    R(11,101,486,55); R(12,132,488,80); R(13,168,488,122); R(14,240,490,200)
    p.text(720,101,'split',10,GREY,at='lm'); p.text(720,132,'VFO or\nmemory',10,GREY,at='lm'); p.text(720,168,'RIT/\u0394TX',10,GREY,at='lm'); p.text(720,240,'scope',10,GREY,at='lm')
    p.text(80,128,'frequency',10,GREY,at='rm'); p.text(80,168,'what is on',10,GREY,at='rm'); p.text(80,206,'meter',10,GREY,at='rm'); p.text(80,276,'waterfall',10,GREY,at='rm'); p.text(80,325,'touch keys',10,GREY,at='rm')
    p.text(x0+250,368,'Our own drawing, to show where things are. The real screen differs in detail.',9.5,GREY)
    p.save(out(A,'screen.png'))
def a_rest():
    links(out(A,'connections.png'),'IC-7300MKII',[('L',85,'Antenna','50 ohm coax, HF and 6 m','ANT',INK),('L',155,'Ground rod','short, heavy wire','GND',GREEN),('L',225,'Power supply','13.8 V DC, 21 A or more','DC 13.8 V',RED),('L',295,'Paddle or key','for CW','KEY',PURPLE),
        ('R',85,'Computer','logging, FT8, sound','USB',BLUE),('R',155,'Network','clock, remote use','LAN',ORANGE),('R',225,'Loudspeaker','4 to 8 ohm','EXT-SP',GREY),('R',295,'Microphone, headphones','on the front','MIC, PHONES',INK)],350)
    links(out(A,'amplifier.png'),'IC-7300MKII',[('L',85,'Amplifier: RF input','drive power','ANT',INK),('R',85,'Amplifier: keying','16 V, 0.5 A at the most','SEND',ORANGE),('R',155,'Amplifier: ALC output','0 to -6 V, never positive','ALC',PURPLE),('L',155,'Ground','radio and amplifier','GND',GREEN)],215)
    links(out(A,'computer.png'),'IC-7300MKII',[('L',85,'Frequency, mode, PTT','COM port A: "Serial Port A (CI-V)"','USB',BLUE),('L',150,'CW or RTTY keying','COM port B, or RTTY text','USB',PURPLE),('R',85,'Sound to the computer','what the radio receives','USB',GREEN),('R',150,'Sound from the computer','what the radio sends','USB',RED)],215,'All four go through\none USB cable')
    filters(out(A,'pbt.png'),[('PBT off',[(-44,44,BLUE),(-44,44,ORANGE)],'Both filters cover each other.\nThe noise comes through.',[30]),('Inner knob turned',[(-44,44,BLUE),(-70,14,ORANGE)],'What is left is narrower:\nthe noise is cut.',[30]),('Both turned the same way',[(-66,20,BLUE),(-66,20,ORANGE)],'Works as IF shift: same\nwidth, but moved.',[36])])
    split(out(A,'split.png'),'VFO A  14.195','VFO B  14.200','the frequency on the screen','hold XFC and turn the dial')
    p=Pic(800,240)
    sockets(p,90,130,62,{1:(-32,-30),2:(-42,2),3:(-28,34),4:(0,42),5:(28,34),6:(42,2),7:(32,-30),8:(0,0)},[(1,'microphone'),(2,'+8 V, 10 mA at the most'),(3,'up / down keys'),(4,'low when the squelch opens'),(5,'PTT'),(6,'PTT ground'),(7,'microphone ground'),(8,'received sound')],'MIC, seen from the front')
    plug(p,470,95,'tip: dot','ring: dash','sleeve: common','KEY plug, paddle'); p.text(640,190,'Straight key: tip and sleeve only,\nand choose Straight as the key type',10,GREY)
    p.save(out(A,'plugs.png'))
    P13={1:(-33,34),2:(-11,34),3:(11,34),4:(33,34),5:(-33,11),6:(-11,11),7:(11,11),8:(33,11),9:(-33,-12),10:(-11,-12),11:(11,-12),12:(33,-12),13:(0,-37)}
    p=Pic(800,200); sockets(p,90,115,68,P13,[(1,'8 V, 10 mA'),(2,'ground'),(3,'SEND: ground it to transmit'),(4,'not used'),(5,'band voltage, 0 to 8 V'),(6,'ALC, -6 to 0 V'),(7,'not connected'),(8,'13.8 V, 1 A at the most'),(9,'not used'),(10,'RTTY keying'),(11,'sound in, about 100 mV'),(12,'sound out, 100 to 300 mV'),(13,'low when the squelch opens')],'ACC, seen from behind'); p.save(out(A,'acc.png'))
    p=Pic(800,200); sockets(p,90,115,68,P13,[(1,'8 V, 10 mA'),(2,'ground'),(3,'SEND for HF and 50 MHz'),(4,'data for the AT-180 tuner'),(5,'band voltage, 0 to 8 V'),(6,'ALC, -4 to 0 V'),(7,'SEND for 144 MHz'),(8,'13.8 V, 1 A at the most'),(9,'key line for the AT-180'),(10,'RTTY keying'),(11,'sound in, about 100 mV'),(12,'sound out, 100 to 350 mV'),(13,'low when the squelch opens')],'ACC, seen from behind'); p.save(out(B,'acc.png'))
    table(out(A,'filters.png'),['Mode','FIL1, wide','FIL2, middle','FIL3, narrow'],[['SSB','3.0 kHz','2.4 kHz','1.8 kHz'],['SSB data (FT8, PSK)','3.0 kHz','1.2 kHz','500 Hz'],['CW','1.2 kHz','500 Hz','250 Hz'],['RTTY','2.4 kHz','500 Hz','250 Hz'],['AM','9 kHz','6 kHz','3 kHz'],['FM (fixed)','15 kHz','10 kHz','7 kHz']],[220,150,150,150],11.5,(0,))
    table(out(A,'menu.png'),['MENU, then','What it is for'],[['SCOPE','Spectrum and waterfall over the full screen'],['AUDIO','The received sound as a spectrum and as a wave'],['VOICE','Record and send voice messages T1 to T8 (SSB, AM, FM)'],['KEYER/DECODE','CW messages M1 to M8, and reading CW as text (CW)'],['RTTY DECODE','Reading RTTY, and messages RT1 to RT8 (RTTY)'],['RECORD','Record contacts on the SD card, and play them'],['MEMORY, MPAD','Lists of the memory channels and of the memo pads'],['SCAN','Search a range, the memories, or around a frequency'],['SWR','Plot the SWR across a band'],['PRESET','Sets of settings for data modes, FT8 for example'],['SET','All settings: Function, Tone Control/TBW, Connectors, Network, Display, Time Set, CW-KEY Set, SD Card, Others']],[190,560],11.5,(0,))

# ---------------- Icom IC-706MKII ----------------
def b_front():
    S=.93; p=Pic(800,380); X=lambda x:(x-181)*S+48; Y=lambda y:(y-237)*S+52
    p.box(X(181),Y(237),756*S,283*S,10,BODY,INK,2); p.box(X(268),Y(243),614*S,265*S,10,(204,212,221),INK,1.2)
    K=lambda x,y,w,h,t='',s=8: p.key(X(x),Y(y),w*S,h*S,t,s)
    K(190,293,56,30,'POWER',8); p.text(X(219),Y(338),'P.AMP/ATT',7.5); K(195,346,50,26); p.text(X(219),Y(383),'TUNER/CALL',7.5); K(195,391,50,26)
    p.circ(X(219),Y(359),3,GREEN,None); p.circ(X(219),Y(404),3,RED,None); p.text(X(219),Y(434),'PHONES',7.5); p.jack(X(219),Y(465),19)
    p.text(X(312),Y(262),'AF / RF-SQL',8); p.knob(X(308),Y(314),38,23); K(300,373,46,28); p.circ(X(323),Y(387),3,GREEN,None); p.text(X(283),Y(387),'RIT/\nSUB',7.5); p.text(X(310),Y(412),'M-CH / SHIFT',8); p.knob(X(308),Y(462),36,22)
    p.text(X(500),Y(266),'IC-706MKII',10,INK,True); p.box(X(357),Y(278),286*S,164*S,8,DARK); p.box(X(365),Y(287),270*S,147*S,3,(204,214,176))
    k=(40,48,34); p.text(X(440),Y(302),'USB',10,k,True); p.text(X(500),Y(334),'14.250.00',31,k,True); p.text(X(384),Y(368),'S  1  3  5  7  9  20  40   VFO A',8.5,k,False,'lm')
    for i in range(12): p.box(X(388)+i*7,Y(380),5,9,0,k,None)
    p.text(X(618),Y(390),'1CH',9,k,True,'rm'); p.text(X(500),Y(416),'M1   SPL   A/B   A=B',14,k,True)
    for x,t,w in [(365,'MENU',48),(424,'F-1',66),(502,'F-2',66),(580,'F-3',66)]: K(x,468,w,26,t,9)
    p.text(X(706),Y(263),'MODE',8); K(686,272,46,26); p.text(X(682),Y(305),'TS',8); K(664,313,42,24); p.circ(X(684),Y(358),5,GREEN); p.text(X(700),Y(358),'RX',7.5); p.circ(X(684),Y(380),5,RED); p.text(X(700),Y(380),'TX',7.5)
    p.text(X(684),Y(406),'DISPLAY',8); K(664,414,42,26); p.text(X(714),Y(448),'LOCK',8); K(690,457,46,26)
    p.knob(X(812),Y(379),98,72,(70,82,98)); p.circ(X(812),Y(332),17,(110,122,138)); K(882,252,42,28,'\u25b2',10); p.text(X(903),Y(289),'BAND',7.5); p.text(X(903),Y(466),'BAND',7.5); K(882,474,42,28,'\u25bc',10); p.box(X(925),Y(382),14*S,24*S,2,GREY)
    n=p.num; y0,y1=22,Y(520)+34
    n(1,20,Y(308),(X(194),Y(308))); n(2,20,Y(359),(X(199),Y(359))); n(3,20,Y(404),(X(199),Y(404))); n(4,20,Y(465),(X(205),Y(465)))
    n(5,X(308),y0,(X(308),Y(310))); n(6,X(345),y0,(X(337),Y(300))); n(7,X(500),y0,(X(480),Y(290))); n(8,X(660),y0,(X(676),Y(322))); n(9,X(708),y0,(X(708),Y(283))); n(10,X(812),y0,(X(812),Y(352))); n(11,X(903),y0,(X(903),Y(260)),); 
    n(12,X(275),y1,(X(280),Y(476))); n(13,X(308),y1,(X(308),Y(470))); n(14,X(348),y1,(X(330),Y(392))); n(15,X(389),y1,(X(389),Y(488))); n(16,X(535),y1,(X(457),Y(488)),(X(535),Y(488)),(X(613),Y(488))); n(17,X(675),y1,(X(676),Y(432))); n(18,X(713),y1,(X(713),Y(476))); n(19,X(903),y1,(X(903),Y(494))); n(20,780,Y(393),(X(934),Y(393)))
    p.save(out(B,'front.png'))
def b_rear():
    S=1.02; p=Pic(800,300); X=lambda x:(x-165)*S+44; Y=lambda y:(y-295)*S+50
    p.box(X(165),Y(295),532*S,186*S,10,BODY,INK,2)
    for i in range(8): p.box(X(256)+i*23,Y(318),14,150*S,6,(200,208,218),GREY,1)
    p.coax(X(203),Y(350),26); p.text(X(203),Y(312),'ANT 1',8,INK,True); p.coax(X(203),Y(430),26); p.text(X(203),Y(469),'ANT 2',8,INK,True); p.circ(X(246),Y(456),9,(230,214,150)); p.text(X(246),Y(438),'GND',7.5,INK,True)
    p.box(X(438),Y(305),254*S,168*S,6,(236,240,245)); p.circ(X(474),Y(346),29,(205,212,220)); p.circ(X(474),Y(346),23,WHITE); p.text(X(474),Y(385),'ACC',8,INK,True)
    for j,row in enumerate([4,4,4,1]):
        for i in range(row): p.circ(X(474)+(i-(row-1)/2)*8.5,Y(346)+10-j*8,2,INK,None)
    p.jack(X(526),Y(332),11); p.text(X(526),Y(352),'RTTY',7.5,INK,True); p.jack(X(560),Y(332),11); p.text(X(560),Y(352),'REMOTE',7,INK,True); p.box(X(580),Y(318),44*S,40*S,2,DARK); p.box(X(587),Y(324),30*S,16*S,1,(205,212,220)); p.text(X(602),Y(367),'MIC',8,INK,True)
    p.jack(X(653),Y(340),19); p.text(X(653),Y(367),'KEY',8,INK,True); p.box(X(452),Y(424),76*S,24*S,3,DARK); p.text(X(490),Y(460),'TUNER',8,INK,True); p.jack(X(563),Y(434),14); p.text(X(563),Y(460),'EXT SP',7.5,INK,True)
    p.box(X(592),Y(402),92*S,48*S,4,DARK); p.box(X(600),Y(408),26*S,36*S,2,RED); p.box(X(650),Y(408),26*S,36*S,2,INK,GREY); p.text(X(638),Y(461),'DC 13.8 V',8,INK,True); p.text(X(613),Y(426),'+',13,WHITE,True); p.text(X(663),Y(426),'\u2212',13,WHITE,True)
    p.box(640,50,140,190,8,BODY,INK,1.6); p.text(710,64,'on the side',9.5,GREY)
    for i,(t) in enumerate(['COMP\nGAIN','BEEP/\nSIDE T','VOX\nGAIN','ANTI\nVOX']):
        x=675+(i%2)*70; y=108+(i//2)*84; p.circ(x,y,13,WHITE); p.line([(x-6,y),(x+6,y)],INK,2.4); p.line([(x,y-6),(x,y+6)],INK,2.4); p.text(x,y+30,t,8,INK,True); p.num(11+i,x+24,y-18,(x+5,y-4))
    n=p.num; y1=Y(481)+34
    n(1,18,Y(350),(X(192),Y(350))); n(2,18,Y(430),(X(192),Y(430))); n(3,X(246),y1,(X(246),Y(458))); n(4,X(474),20,(X(474),Y(330))); n(5,X(526),20,(X(526),Y(330))); n(6,X(560),20,(X(560),Y(330))); n(7,X(602),20,(X(602),Y(325))); n(8,X(653),20,(X(653),Y(336)))
    n(9,X(490),y1,(X(490),Y(438))); n(10,X(563),y1,(X(563),Y(438))); n(15,X(638),y1,(X(638),Y(440)))
    p.save(out(B,'rear.png'))
def b_rest():
    p=Pic(800,392); cols=[('M  menus',20,[('M1','split, VFOs',['SPL','A/B','A=B']),('M2','memories',['MW','M>V','V/M']),('M3','filter, noise, meter',['FIL','NB','MET']),('M4','SSB and AM',['VOX','COM','AGC']),('M4','CW',['1/4','BRK','AGC']),('M4','RTTY',['1/4','','AGC']),('M4','FM',['VOX','COM','TON'])]),
        ('S  menus',284,[('S1','memo pads',['MW','MPW','MPR']),('S2','scanning',['SCN','PRI','V/M']),('S3','band memories',['7','50','144'])]),('G  menus',548,[('G1','band scope',['step','back','start']),('G2','IF shift',['','','']),('G3','transmit frequency',['','','']),('G4','memory name',['','','edit'])])]
    for t,x,rows in cols:
        p.box(x,40,232,340,10,PALE,(200,207,216),1.2); p.text(x+116,60,t,13,INK,True)
        for i,(m,what,ks) in enumerate(rows):
            y=80+i*42; p.text(x+12,y+17,m,12,BLUE,True,'lm'); p.text(x+42,y+4,what,8.5,GREY,False,'lm')
            for j,k in enumerate(ks):
                if k: p.key(x+42+j*61,y+12,57,19,k,9)
    p.arrow(256,58,282,58,BLUE,3,9); p.arrow(520,58,546,58,BLUE,3,9); p.text(400,20,'DISPLAY goes from M to S to G and back.   MENU goes to the next line.   F-1, F-2 and F-3 are the three keys of the line.',10.5,INK)
    p.save(out(B,'menus.png'))
    table(out(B,'quickset.png'),['Item','SSB, AM, FM','CW','RTTY'],[['Q1','RF POWER','RF POWER','RF POWER'],['Q2','MIC GAIN','CW PITCH','RTTY TONE'],['Q3','VOX DELAY','BK-IN DELAY','RTTY SHIFT'],['Q4','CARRIER Freq (SSB)\nRPTR TONE (FM)','CW PADDLE','RTTY KEYING'],['Q5','TONE SQL (FM)','KEY SPEED','\u2013'],['Q6','\u2013','RATIO','\u2013']],[70,230,200,200],11.5,(0,))
    table(out(B,'initialset.png'),['No.','Shown as','What it sets','No.','Shown as','What it sets'],[[str(a),b,c,str(a+14),d,e] for a,(b,c,d,e) in enumerate([('BEEP','key beeps','QUICK SPLIT','quick split on or off'),('BAND BEEP','beep at band edges','SPL OFFSET','quick split distance'),('AUTO OFF','switches itself off','DUP OFFSET','repeater distance (FM)'),('PEAK HOLD','meter holds the peak','SPLIT LOCK','transmit tuning while locked'),('BACK LIGHT','display light','OPT. FIL 1','which extra filter is fitted'),('SPEECH LANG','voice unit: language','OPT. FIL 2','the second extra filter'),('SPEECH SPD','voice unit: speed','RF GAIN','what the RF/SQL knob does'),('S-LVL SPCH','voice unit: signal','AM NB','noise blanker in AM'),('SCAN RESUME','go on after a signal','POW ON CHK','shows the power at start'),('SCAN SPEED','scan speed','SUBDIAL RIT','RIT or second dial'),('U/D SPEED','speed of up and down','CI-V ADDRES','address, 4E'),('A-TUNE START','tuner starts itself','CI-V BAUD','data speed'),('PTT TUNE','AH-3 tunes with PTT','CI-V TRN','reports changes'),('PAD CH','5 or 10 memo pads','CI-V 731','for the old IC-735')],1)],[38,130,170,42,130,240],10.5,(0,1,3,4))
    links(out(B,'connections.png'),'IC-706MKII',[('L',85,'HF and 6 m antenna','50 ohm coax','ANT 1',INK),('L',155,'2 m antenna','50 ohm coax','ANT 2',ORANGE),('L',225,'Ground','short, heavy wire','GND',GREEN),('L',295,'Power supply or battery','13.8 V DC, 20 A. Never 24 V','DC 13.8 V',RED),('R',85,'Microphone','front or rear, not both','MIC',INK),('R',155,'Paddle or key','for CW','KEY',PURPLE),('R',225,'Loudspeaker','4 to 16 ohm','EXT SP',GREY),('R',295,'Tuner, data box','AT-180, sound card interface','ACC',BLUE)],350)
    links(out(B,'computer.png'),'IC-706MKII',[('L',85,'CI-V interface','CT-17 or a USB CI-V cable','REMOTE',BLUE),('L',150,'Keying (PTT)','pin 3: HF and 6 m, pin 7: 2 m','ACC',ORANGE),('R',85,'Sound to the computer','pin 12, not affected by the volume','ACC',GREEN),('R',150,'Sound from the computer','pin 11, about 100 mV','ACC',RED)],215,'Ground is ACC pin 2')
    filters(out(B,'shift.png'),[('SHIFT turned left',[(-70,18,BLUE)],'The low side comes in,\nthe high side is cut.',[38]),('SHIFT in the middle',[(-44,44,BLUE)],'Normal position.',[]),('SHIFT turned right',[(-18,70,BLUE)],'The high side comes in,\nthe low side is cut.',[-38])])
    split(out(B,'split.png'),'VFO A  14.195','VFO B  14.200','turn the dial','hold F-3 (XFC) and turn the dial')
    p=Pic(800,250); plug(p,30,95,'tip: dot','ring: dash','sleeve: common','KEY plug, paddle, 6.35 mm'); p.text(150,190,'Straight key: tip and sleeve only,\nand set CW PADDLE to OFF',10,GREY)
    p.text(600,30,'MIC socket, seen from behind',12,INK,True); p.box(505,50,190,64,4,DARK)
    for i,t in enumerate(['+8 V','up/down','sound out','PTT','mic ground','mic','ground','squelch']):
        x=522+i*22; p.box(x-6,56,12,34,1,(230,214,150)); p.text(x,102,str(i+1),9.5,WHITE,True)
        q=i<4; yy=130+(i%4)*17; xx=430 if q else 620; p.text(xx+8,yy,str(i+1),10,BLUE,True); p.text(xx+20,yy,t,10,INK,False,'lm')
    p.text(600,214,'Never short pin 1 to ground: it can damage the radio.',10,RED,True); p.save(out(B,'plugs.png'))

# ---------------- Xiegu G90 ----------------
def c_front():
    S=1.32; p=Pic(800,372); X=lambda x:(x-207)*S+66; Y=lambda y:(y-196)*S+58
    for i,x in enumerate((368,410,453,494)): p.box(X(x)-16,Y(196)-9,32,12,3,WHITE); 
    p.box(X(207),Y(196),506*S,204*S,8,BODY,INK,2)
    for x,y in ((225,215),(694,215),(225,380),(694,380)): p.circ(X(x),Y(y),8,WHITE,GREY); p.line([(X(x)-4,Y(y)),(X(x)+4,Y(y))],GREY,2)
    p.text(X(286),Y(211),'VOL',8,INK,True); p.knob(X(286),Y(250),40,29); p.circ(X(242),Y(260),7,GREEN); p.key(X(226),Y(287),34*S,22*S,'power',8); p.text(X(318),Y(298),'XIEGU',8.5,INK,True); p.knob(X(286),Y(346),40,29)
    p.text(X(372),Y(212),'G90',12,INK,True); p.text(X(470),Y(212),'HF TRANSCEIVER',7.5,INK); p.box(X(351),Y(225),162*S,136*S,6,SCREEN); p.text(X(432),Y(293),'screen',14,CYAN)
    for x,a,b in [(338,'PRE','ATT'),(378,'CMP','F-L'),(417,'NB','F-H'),(456,'AGC','SPL'),(496,'VM','')]: p.key(X(x),Y(371),30*S,14*S,a,8); p.text(X(x+15),Y(392),b,7.5,BLUE,True)
    for x,t in [(533,'FUNC'),(573,'MW\nMC'),(613,'A/B\nA>B')]: p.key(X(x),Y(219),28*S,19*S,t,7)
    p.circ(X(547),Y(255),6,GREEN); p.text(X(547),Y(269),'F',8,INK,True); p.circ(X(626),Y(255),6,ORANGE); p.text(X(626),Y(269),'\u0394',8,INK,True); p.knob(X(587),Y(334),66,50,(70,82,98))
    for y,t in [(244,'TUNE'),(274,'POW'),(303,'KEY'),(333,'LOCK')]: p.key(X(657),Y(y),34*S,18*S,t,8)
    n=p.num; y1=352
    n(1,24,Y(250),(X(272),Y(250))); n(2,24,Y(272),(X(240),Y(262))); n(3,24,Y(298),(X(230),Y(298))); n(4,24,Y(346),(X(272),Y(346)))
    n(5,X(368),18,(X(368),Y(192))); n(6,X(410),18,(X(410),Y(192))); n(7,X(453),18,(X(453),Y(192))); n(8,X(494),18,(X(494),Y(192)))
    n(9,X(547),18,(X(547),Y(224))); n(10,X(587),18,(X(587),Y(224))); n(11,X(627),18,(X(627),Y(224))); n(12,776,Y(253),(X(688),Y(253))); n(13,776,Y(283),(X(688),Y(283))); n(14,776,Y(312),(X(688),Y(312))); n(15,776,Y(342),(X(688),Y(342)))
    for i,x in enumerate((353,393,432,471,511)): n(16+i,X(x),y1,(X(x),Y(381)))
    n(21,X(587),y1,(X(587),Y(362))); p.save(out(G,'front.png'))
def c_rear():
    S=.98; p=Pic(800,300); X=lambda x:(x-221)*S+24; Y=lambda y:(y-770)*S+62
    p.box(X(221),Y(770),489*S,195*S,8,BODY,INK,2)
    for i in range(14): p.box(X(292)+i*24,Y(944),17,14,2,(200,208,218),GREY,1)
    p.coax(X(302),Y(866),34); p.text(X(302),Y(812),'ANT',11,INK,True)
    for x,t in [(366,'KEY'),(417,'COMM'),(469,'I/Q')]: p.jack(X(x),Y(841),12); p.text(X(x),Y(816),t,9,INK,True)
    p.circ(X(526),Y(841),26,(205,212,220)); p.circ(X(526),Y(841),19,WHITE); p.text(X(526),Y(804),'ACC',9,INK,True)
    for dx,dy in [(-4.5,-10),(4.5,-10),(-11,0),(-2.5,0),(11,0),(-9,9),(0,9),(9,9)]: p.circ(X(526)+dx,Y(841)+dy,2,INK,None)
    p.box(X(600),Y(828),66*S,26*S,3,DARK); p.circ(X(624),Y(841),7,WHITE,None); p.box(X(638),Y(834),13,13,1,WHITE,None); p.text(X(634),Y(810),'DC IN',10,INK,True); p.circ(X(634),Y(894),22,(230,214,150)); p.text(X(634),Y(930),'ground',8.5,INK,True)
    n=p.num; y1=Y(965)+32
    n(1,X(302),20,(X(302),Y(845))); n(2,X(366),20,(X(366),Y(835))); n(3,X(417),20,(X(417),Y(835))); n(4,X(469),20,(X(469),Y(835))); n(5,X(526),20,(X(526),Y(828))); n(6,X(634),20,(X(634),Y(836))); n(7,X(634),y1,(X(634),Y(905)))
    p.text(655,20,'the sides of the head unit',10,GREY)
    p.box(540,62,110,191,8,BODY,INK,1.6); p.text(595,80,'left side',9.5,GREY); p.jack(595,122,12); p.text(595,146,'headphones',8.5,INK,True); p.jack(595,186,12); p.text(595,210,'COMM',9,INK,True)
    p.box(668,62,110,191,8,BODY,INK,1.6); p.text(723,80,'right side',9.5,GREY); p.box(700,136,46,40,2,DARK); p.box(708,142,30,16,1,(205,212,220)); p.text(723,190,'MIC',9,INK,True)
    n(8,560,102,(589,118)); n(9,560,166,(589,182)); n(10,688,116,(712,146)); p.save(out(G,'rear.png'))
def c_screen():
    p=Pic(800,372); p.lead=(64,150,226); x0,y0,w,h=205,20,390,312; p.box(x0,y0,w,h,4,SCREEN,INK,2); t=lambda x,y,s,sz=11,c=WHITE,b=False,at='lm': p.text(x0+x,y0+y,s,sz,c,b,at)
    for i,(k,ww) in enumerate([('P',18),('NB',26),('T',18),('CMP',34),('SQL',34),('VOX',36)]):
        x=8+[0,22,52,74,112,150][i]; p.box(x0+x,y0+8,ww,17,3,WHITE,None); t(x+ww/2,16,k,9.5,INK,True,'mm')
    t(202,16,'AGC-S',12); t(382,16,'13.8V',13,GREEN,True,'rm'); t(8,46,'USB',14,CYAN,True); t(8,68,'V-A',12); t(52,56,'07.150.00',34,YELLOW,True); t(8,100,'V-B',12); t(52,100,'14.250.00',24,WHITE,True)
    for i in range(12): p.box(x0+282+i*8,y0+34,5,12,0,GREEN if i<8 else (60,68,80),None)
    p.poly([(x0+286,y0+108),(x0+300,y0+66),(x0+354,y0+66),(x0+368,y0+108)],(70,130,190)); p.line([(x0+278,y0+108),(x0+376,y0+108)],WHITE,1.3); t(327,58,'B2700',9.5,WHITE,False,'mm')
    t(8,130,'S',11); t(8,150,'Po',11); 
    for i in range(24): p.box(x0+30+i*9,y0+134,7,12,0,GREEN if i<14 else RED if i>17 else (70,80,92),None)
    t(300,126,'SWR',10); p.box(x0+262,y0+134,116,12,1,None,WHITE,1); p.box(x0+262,y0+134,20,12,1,WHITE,None)
    for i in range(5): p.line([(x0+4,y0+174+i*17),(x0+w-4,y0+174+i*17)],(40,60,84),1)
    t(380,182,'-90dBm',11,WHITE,False,'rm')
    import random; r=random.Random(9); pts=[]
    for i in range(0,382,3):
        v=4+r.random()*4
        for c,a in ((60,24),(191,46),(290,30)): v+=a*max(0,1-abs(i-c)/9)
        pts.append((x0+4+i,y0+246-v))
    p.line(pts,CYAN,1.4)
    for i in range(0,382,3):
        for j in range(14):
            v=r.random()*.3
            for c in (60,191,290): v+=max(0,1-abs(i-c)/8)*.8*(r.random()>.3)
            v=min(1,v); p.d.rectangle(p._r(x0+4+i,y0+250+j*4,x0+7+i,y0+254+j*4),(int(14+200*v),int(30+170*v),int(90+80*v)))
    p.line([(x0+195,y0+165),(x0+195,y0+306)],WHITE,1)
    for n,y,tx,ty,s in [(1,36,10,16,'what is on'),(2,66,10,46,'mode'),(3,98,54,58,'frequency in use'),(4,130,54,100,'the other VFO'),(5,166,32,140,'signal, or power\nwhile sending'),(6,296,14,280,'waterfall')]: p.num(n,186,y0+y-20 if n<6 else y0+280,(x0+tx,y0+ty)); p.text(168,y0+y-20 if n<6 else y0+280,s,10,GREY,at='rm')
    for n,y,tx,ty,s in [(7,16,380,16,'supply voltage'),(8,42,376,40,'volume'),(9,86,362,86,'receive filter'),(10,140,376,140,'SWR while sending'),(11,184,378,182,'signal strength'),(12,226,376,226,'spectrum, 48 kHz')]: p.num(n,614,y0+y,(x0+tx,y0+ty)); p.text(632,y0+y,s,10,GREY,at='lm')
    p.text(400,352,'Our own drawing, to show where things are. The real screen differs in detail.',9.5,GREY); p.save(out(G,'screen.png'))
def c_rest():
    table(out(G,'keys.png'),['Key','Short press','FUNC, then the key','Long press'],[['PRE/ATT','preamplifier, attenuator, neither','\u2013','\u2013'],['CMP','speech compression on or off','F-L: filter 1 as the default','filter back to normal'],['NB','noise blanker: on, level, width','F-H: filter 2 as the default','filter back to normal'],['AGC','slow, fast, automatic, off','SPL: split on or off','RF gain'],['VM','frequency or memory channel','\u2013','type your callsign'],['MW/MC','save a memory','clear a memory','\u2013'],['A/B','change VFO','A>B: copy A to B','\u2013'],['TUNE','tuner in or out','\u2013','2 s: tune'],['POW','power, SWR limit','mic gain, sound input','SWR scan'],['KEY','speed, key type, mode, QSK, QSK time, ratio','sidetone volume and pitch, CW filter','CW decoder'],['LOCK','lock, screen brightness','spectrum scale and smoothing','lock'],['Volume knob','loudspeaker or headphones','VOX on, gain, anti-VOX, delay','\u2013'],['Lower left knob','receive filter','\u2013','choose what the knob does'],['Main knob','tuning step; saves a setting','\u2013','RIT']],[120,230,230,170],10.5,(0,))
    links(out(G,'connections.png'),'G90',[('L',85,'Antenna','50 ohm coax','ANT',INK),('L',155,'Ground','a short wire','ground',GREEN),('L',225,'Power supply or battery','10.5 to 16.5 V DC, 8 A','DC IN',RED),('R',85,'Hand microphone','right side of the head','MIC',INK),('R',155,'Headphones','stereo plug only','left side',GREY),('R',225,'Paddle or key','3.5 mm stereo plug','KEY',PURPLE)],280)
    links(out(G,'computer.png'),'G90',[('L',85,'Frequency, mode','USB-to-serial cable, or DE-19','COMM (head)',BLUE),('L',150,'Keying (PTT)','or use VOX','ACC',ORANGE),('R',85,'Sound to the computer','AF-OUT; level: AUX OUT','ACC',GREEN),('R',150,'Sound from the computer','AF-IN; level: AUX IN','ACC',RED)],215,'The DE-19 box does all\nfour with one USB cable')
    split(out(G,'split.png'),'VFO A  14.195','VFO B  14.200','set this first','then A/B and set this')
    p=Pic(800,310); plug(p,30,80,'tip: dot','ring: dash','sleeve: common','KEY plug, 3.5 mm'); plug(p,300,80,'tip: TXD','ring: RXD','sleeve: ground','COMM plug, 3.5 mm')
    p.text(655,28,'ACC, seen from behind',12,INK,True); p.circ(655,100,56,(205,212,220),INK,2); p.circ(655,100,48,WHITE,INK,1); p.box(647,138,16,10,2,(205,212,220),INK,1)
    for dx,dy,a in [(-10,-26,'A'),(10,-26,'B'),(-27,0,'C'),(-6,0,'D'),(27,0,'E'),(-24,24,'F'),(0,24,'G'),(24,24,'H')]: p.circ(655+dx,100+dy,8.5,PALE,INK,1); p.text(655+dx,100+dy-.5,a,8.5,INK,True)
    for i,(a,t) in enumerate([('A','PTT'),('B','band voltage'),('C','AF-IN: sound to the radio'),('D','AF-OUT: sound to the computer'),('E','ALC'),('F','not connected'),('G','ground'),('H','8 V')]): p.text(572+(i%2)*0,180+i*15,a,10,BLUE,True); p.text(584,180+i*15,t,10,INK,False,'lm')
    p.box(30,195,480,100,8,PALE,(200,207,216),1); p.text(44,212,'DC IN on models up to the middle of 2024',11,INK,True,'lm'); p.box(60,232,90,40,4,DARK); p.circ(88,252,9,WHITE,None); p.box(114,244,16,16,1,WHITE,None)
    p.line([(160,244),(220,244)],INK,4); p.line([(160,262),(220,262)],RED,4); p.text(230,244,'round hole: minus, black wire',10.5,INK,at='lm'); p.text(230,262,'square hole: plus, red wire',10.5,RED,at='lm'); p.text(44,284,'Later models have a Powerpole connector.',10,GREY,at='lm'); p.save(out(G,'plugs.png'))
    filters(out(G,'filters.png'),[('SSB: 300 to 3000 Hz',[(-44,44,BLUE)],'Normal width.',[34]),('Narrower',[(-44,18,BLUE)],'Press the lower left knob,\nthen turn it.',[34]),('CW: 500 Hz',[(-14,14,BLUE)],'300 Hz for the CW decoder.',[-40,34])])
    table(out(G,'menu.png'),['No.','Shown as','What it sets','Normal'],[['1','Handle up/down','what the microphone\u2019s up and down keys change: frequency, band or volume','frequency'],['2','Handle F1','microphone key F1: preamplifier, split, noise blanker, compression or AGC','PRE/ATT'],['3','Handle F2','microphone key F2: the same choices','SPLT'],['4','LCD BL','screen brightness, 10 to 100%','80%'],['5','AUX IN Volum','sound from the computer, 0 to 15','8'],['6','AUX OUT Volum','sound to the computer, 0 to 15','15'],['7','RCLK Tune','corrects the frequency display','0 Hz'],['8','Band Stack Mode','HAM: amateur bands only; FULL: broadcast bands too','HAM'],['9','ON/OFF Beep','beep at start and end','on'],['10','Version','firmware of the body (BASE) and the head (APP)','']],[44,140,460,100],11,(0,1))
if __name__=='__main__':
    for r in (A,B,G): os.makedirs(os.path.join(H,r),exist_ok=True)
    for f in (a_front,a_rear,a_screen,a_rest,b_front,b_rear,b_rest,c_front,c_rear,c_screen,c_rest): f()

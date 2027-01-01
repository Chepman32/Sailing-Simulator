"""Art direction and shared atlas layout for the island residents."""
from pathlib import Path
from typing import NamedTuple

WORK = Path(__file__).resolve().parents[1] / 'Saved/IslandCast'
SYSTEM = WORK / 'system'
DATA = WORK / 'mpfb2/src/mpfb/data'
TAKES = dict(Walk=16, Wait=16, Converse=8, Welcome=8, Workshop=8, Counter=8, Dance=8)


class Resident(NamedTuple):
    name: str
    frame: str
    skin: str
    age: float
    muscle: float
    build: float
    shape: str
    hair: str
    brow: int
    iris: str
    suit: str
    shoes: int
    shirt: str
    denim: str
    hair_tint: str

    @property
    def sex(self):
        return 'female' if self.frame == 'Mara' else 'male'

    def parts(self):
        return dict(eyes='eyes/high-poly', brows=f'eyebrows/eyebrow{self.brow:03}',
                    lashes='eyelashes/eyelashes01', hair='hair/'+self.hair,
                    suit='clothes/'+self.sex+'_'+self.suit,
                    shoes=f'clothes/shoes{self.shoes:02}')


# Each frame shares one bind pose, including its fingertip pivots.
CAST = [
    Resident('Teo','Teo','young_caucasian_male',.10,.47,.03,'square','short02',1,'brown','casualsuit06',5,'d6c6ad','4a6374','704832'),
    Resident('Mara','Mara','young_african_female',.06,.27,.11,'oval','bob02',5,'brown','casualsuit02',6,'de704c','334e64','3a2925'),
    Resident('Luis','Teo','middleage_african_male',.50,.25,.25,'rectangular','short01',8,'brownlight','worksuit01',3,'648998','33445a','34272a'),
    Resident('Hana','Mara','middleage_asian_female',.32,.08,.08,'diamond','bob01',10,'brown','casualsuit01',5,'458780','373d4c','45312c'),
    Resident('Noa','Mara','young_caucasian_female2',.08,.22,-.20,'oval','ponytail01',2,'green','casualsuit02',5,'298892','58819a','935732'),
    Resident('Idris','Teo','young_african_male',.08,.60,.09,'diamond','short01',4,'brown','casualsuit06',6,'ca6d4a','344452','332320'),
    Resident('Nico','Teo','middleage_caucasian_male',.48,.15,.28,'round','short04',9,'grey','casualsuit03',1,'547c90','6a6254','695649'),
    Resident('Mei','Mara','young_asian_female',.04,.22,-.15,'round','bob02',3,'brown','sportsuit01',5,'ca5651','303746','49342d'),
    Resident('Ren','Teo','young_asian_male',.12,.07,-.12,'oval','short04',1,'brown','casualsuit04',5,'e3c88a','505a66','392826'),
    Resident('Ada','Mara','middleage_african_female',.38,.05,.33,'round','braid01',4,'brown','casualsuit01',6,'d39b49','424e54','342721'),
    Resident('Ben','Teo','old_caucasian_male',.83,.08,.12,'rectangular','short02',8,'blue','casualsuit03',4,'846453','383c47','bdb7ad'),
    Resident('Pia','Mara','middleage_caucasian_female',.46,.30,.15,'square','short03',11,'bluegreen','casualsuit01',5,'a33d41','596d85','7d5439'),
    Resident('Kai','Teo','middleage_asian_male',.44,.32,.04,'square','short01',9,'brown','casualsuit06',4,'295663','957957','49342b'),
    Resident('Inez','Mara','young_caucasian_female',.14,.14,.12,'diamond','bob01',3,'brownlight','casualsuit02',5,'f1dfbf','435b68','593523'),
    Resident('Sol','Mara','old_african_female',.68,.22,.07,'oval','short01',1,'brown','casualsuit01',1,'88ac9c','4a5355','968579'),
    Resident('Elio','Teo','young_caucasian_male2',.18,.34,-.15,'oval','short03',4,'blue','worksuit01',2,'c69f6b','44403a','a77146'),
    Resident('Lian','Mara','young_asian_female',.12,.05,.20,'square','braid01',10,'brown','casualsuit02',6,'52537e','7892a6','33251d'),
    Resident('Jules','Teo','old_african_male',.70,.30,.15,'diamond','short01',1,'brown','casualsuit03',4,'9c5247','515454','827367'),
]
# Pixel origins measured from the top left. Skin gets its own full-resolution sheet.
# Extra UV islands address the separate strand and oral textures in the shader.
TILES = dict(locks=(768,1792,256), wisps=(1024,1792,256), teeth=(1280,1280,384), tongue=(1664,1280,384),
             suit=(0,0,1280), shoes=(1280,0,768), hair=(0,1280,768),
             eyes=(768,1280,512), brows=(1280,768,512), lashes=(1792,768,256))

FACE_SHAPES=('Blink','Speak','Smile','Brow','Neck','Purse','Squint','Knit','Seal',
             'Stretch','Cheek','GazeX','GazeY','LidOffset','InnerBrow',
             'HalfSmile','LookUp','Converge','Flare','BrowSide','LipRoll','ChinRaise','SmileEye',
             'LowerLid','Dimple','JawSide','LipLower')

LINEAR_MAPS=('T_SkinDetail','T_FaceZones','T_HairStrands','T_HairBody','T_IrisFibre','T_Jersey','T_Twill')
LINEAR_MAPS+=tuple('T_Dermis_'+actor.name for actor in CAST)
FACE_TEXTURES={name:WORK/(name+'.png') for name in LINEAR_MAPS}
FACE_TEXTURES.update({'T_Iris_'+r.iris:SYSTEM/f'eyes/materials/{r.iris}_eye.png' for r in CAST})
FACE_TEXTURES.update(T_Enamel=SYSTEM/'teeth/teeth_base/teeth.png',
                     T_Tongue=SYSTEM/'tongue/tongue01/tongue01_diffuse.png')

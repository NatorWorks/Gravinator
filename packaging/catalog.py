# Turns the metainfo file into a catalog entry: catalogs want one complete description per language
import copy, sys, xml.etree.ElementTree as E
L = "{http://www.w3.org/XML/1998/namespace}lang"
c = E.parse(sys.argv[1]).getroot()
d = c.find("description"); i = list(c).index(d); c.remove(d)
def pick(node, lang):
    n = copy.deepcopy(node)
    for p in list(n.iter()):
        for k in list(p):
            if k.tag in ("p", "li"):
                if k.get(L) != lang: p.remove(k)
                else: k.attrib.pop(L, None)
    return n
for lang in ("de", None):
    n = pick(d, lang)
    if lang: n.set(L, lang)
    c.insert(i, n)
print(E.tostring(c, encoding="unicode"))

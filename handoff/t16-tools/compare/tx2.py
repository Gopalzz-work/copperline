import pcbnew,json,subprocess
src=open('text.py').read()
strs=['I','A','A\\nB','A\\nB\\nC\\nD\\nE\\nF\\nG\\nH\\nI\\nJ\\nK\\nL\\nM\\nN\\nO\\nP','WWW','⋙','⋙\\n⋙\\n⋙']
import re
src=re.sub(r"strs=\[.*?\]\n",lambda m:"strs=%r\n"%strs,src,count=1,flags=re.S)
src=src.replace("((1,1,.15),(1,1,.3),(2,.7,.1),(.7,2,.1))","((1,1,.15),(.3,5,.05),(.7,2,.1),(5,.3,.05))").replace("(at 200 200 0)","(at 200 200 0)")
exec(src)

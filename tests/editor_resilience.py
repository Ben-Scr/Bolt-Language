#!/usr/bin/env python3
"""Regression cases for partial semantic coloring and real import completion."""
import argparse
from pathlib import Path
import tempfile
from lsp_protocol import Client, position

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--bolt',type=Path,required=True);args=ap.parse_args();passed=0
    with tempfile.TemporaryDirectory(prefix='bolt-editor-resilience-') as directory:
        root=Path(directory);(root/'bolt.project').write_text('{}')
        helper=root/'Helpers.bolt';helper.write_text('namespace Demo.Utility; public class Helper { public: static int Twice(int n){return n*2;} }')
        file=root/'Program.bolt';file.write_text('static class Program {public:void Main(){}}');uri=file.as_uri()
        client=Client(args.bolt);version=0;source=''
        client.request('initialize',{'processId':None,'rootUri':root.as_uri(),'initializationOptions':{'boltSemanticNotifications':True},'capabilities':{}});client.send('initialized',{})
        def update(text):
            nonlocal version,source
            source=text;version+=1
            if version==1:client.send('textDocument/didOpen',{'textDocument':{'uri':uri,'languageId':'bolt','version':version,'text':text}})
            else:client.send('textDocument/didChange',{'textDocument':{'uri':uri,'version':version},'contentChanges':[{'text':text}]})
            client.barrier()
            return client.latest('textDocument/publishDiagnostics',uri)['diagnostics']
        def kind(word,index=0):
            pos=position(source,word,index)
            for token in client.latest('bolt/semanticTokens',uri)['tokens']:
                if token['line']==pos['line'] and token['start']==pos['character']:return token['kind']
            return None
        def check(value,message):
            nonlocal passed
            assert value,message;passed+=1;print('PASS '+message,flush=True)
        def completion(prefix):
            text=prefix+'\nstatic class Program {public:void Main(){}}';update(text)
            result=client.request('textDocument/completion',{'textDocument':{'uri':uri},'position':position(text,'\n',inner=0)})
            check('error' not in result,'completion returns a result for '+prefix)
            return result['result']['items']
        base='''import Demo.Utility
public static class Program {
  public static int Twice(int n) {return n*2;}
  public static void Main() {
    Console.WriteLine("hello 🐈");
    int total = Twice(12);
    Helper.Twice(total);
    int x%s
  }
}
'''
        try:
            # Start with invalid text; this must not depend on a stale good snapshot.
            diagnostics=update(base%'')
            check(bool(diagnostics),'missing semicolon is still diagnosed')
            for word,category,index in [('Program','class',0),('Main','method',0),('Console','class',0),('WriteLine','method',0),('Twice','method',1),('Helper','class',0),('Twice','method',2),('total','variable',1)]:
                check(kind(word,index)==category,f'broken first-open retains {word} occurrence {index} as {category}; received {kind(word,index)}')
            diagnostics=update(base%';');check(not diagnostics,'fixing the syntax removes diagnostics')
            check(kind('WriteLine')=='method','valid source has method color')
            diagnostics=update((base%';').replace('int x;','UnknownThing x;'))
            check(bool(diagnostics),'semantic error retained')
            check(kind('WriteLine')=='method','unrelated semantic error preserves preceding method')
            diagnostics=update((base%';').replace('int x;','int x = ;'))
            check(bool(diagnostics) and kind('Main')=='method' and kind('WriteLine')=='method','incomplete initializer does not clear the scope')
            diagnostics=update((base%';').replace('int x;','int x = "unterminated'))
            check(bool(diagnostics) and kind('WriteLine')=='method','unclosed string retains earlier valid call')
            scoped = '''public class Widget { public: int Value; }
public class Scopes { public: Widget current;
void Run(Widget input) {
    current.Value = 1;
    { Widget current = input; current.Value = 2; }
    current.Value = 3;
    for(int cursor=0;cursor<2;cursor=cursor+1) { Print(cursor); }
    Print(cursor);
    var label = input.Value.ToString(); Print(label.Length);
    input.;
}
}'''
            check(bool(update(scoped)), 'a dangling dot triggers declaration recovery')
            check([kind('current',i) for i in (1,3,4)]==['field','variable','field'],
                  'recovery restores a shadowed field after an inner block')
            check(kind('cursor',4)=='variable' and kind('cursor',5)=='identifier',
                  'a recovered for-loop local expires after the loop')
            check(kind('label',1)=='variable' and kind('Length')=='property',
                  'a completed var initializer provides its member type to later statements')
            # The viewport can begin after recovery has already reached its
            # per-file context limit. It must see exactly the full pass's scope.
            many='public class Calls { public: void Run(string early) {\n'+'early.Trim();\n'*2050
            update(many+'} void Next(string late) { late.Trim(); late.; } }')
            def token_positions(data):
                line=column=0
                for offset in range(0,len(data),5):
                    delta,start,length,category,mods=data[offset:offset+5]
                    line+=delta;column=start if delta else column+start
                    yield (line,column,length,category,mods)
            begin={'line':2047,'character':0}
            end={'line':2051,'character':len(source.splitlines()[-1])}
            doc={'textDocument':{'uri':uri}}
            all_data=client.request('textDocument/semanticTokens/full',doc)['result']['data']
            view_data=client.request('textDocument/semanticTokens/range',
                {**doc,'range':{'start':begin,'end':end}})['result']['data']
            check(list(token_positions(view_data))==[t for t in token_positions(all_data) if t[0]>=2047],
                  'an unfinished viewport spanning the recovery limit preserves full-document colors')

            mixed='\r\n'.join(['public static class Program { static T Identity<T>(T value){return value;}', 'public static void Main() {',
                '  int count = 5; /* 🐈 continued', '     { nested } */ Console.WriteLine($"🐈{count}");',
                '#if false', '  unmatched " inactive', '#endif', '  Console.WriteLine(count);',
                '  Console.WriteLine($"start {count +', '    Identity<int>(count)} end");', '}', '}'])
            check(not update(mixed), 'viewport control contains valid interpolation, inactive code and a multiline comment')
            full=list(token_positions(client.request('textDocument/semanticTokens/full',doc)['result']['data']))
            for name,start,stop in [('mid-comment',(3,3),(3,11)),('emoji and interpolation',(3,23),(3,47)),
                                    ('inactive and macro',(5,2),(6,3)),('part of an identifier',(7,12),(7,16)),
                                    ('multiline interpolation and generic call',(9,6),(9,29))]:
                a,b=({'line':p[0],'character':p[1]} for p in (start,stop))
                data=client.request('textDocument/semanticTokens/range',{**doc,'range':{'start':a,'end':b}})['result']['data']
                expected=[t for t in full if (t[0],t[1]+t[2])>start and (t[0],t[1])<stop]
                check(expected and list(token_positions(data))==expected, 'a valid viewport preserves whole overlapping tokens for '+name)

            # Return to a syntactically valid project before separate import edits.
            items=completion('import ');names={x['label'] for x in items}
            check({'System.IO','System.Threading.Tasks','Math','Ecs','Demo.Utility'}<=names,'empty import lists actual standard and project namespaces')
            by_name={x['label']:x for x in items}
            for name,target in [('File','System.IO.File'),('FileStream','System.IO.FileStream'),('Console','System.Console'),('Task','System.Threading.Tasks.Task')]:
                item=by_name[name]
                check(item['kind']==7 and item['detail']=='class '+target and item['data']['bolt']['type']==target,
                      name+' import identifies its declared class')
            check(all(by_name[n]['kind']==9 for n in ('Ecs','System','System.IO','Demo.Utility','Helpers')),
                  'namespaces and source modules keep module icons')
            check(all(x['kind'] in (7,8,9,13,22) for x in items),'import results contain only types and modules')
            items=completion('import F')
            check(all(x['kind']==7 and x['textEdit']['newText']==x['label'] for x in items)
                  and {'File','FileStream'}<={x['label'] for x in items},'File prefix retains class icons and short import spelling')
            items=completion('import System.');names={x['label'] for x in items}
            check('System.IO' in names and all(n.startswith('System.') for n in names),'dotted import narrows suggestions')
            io=next(x for x in items if x['label']=='System.IO')
            check(io['textEdit']['range']['start']=={'line':0,'character':7} and io['textEdit']['newText']=='System.IO','qualified import replaces entire prefix exactly once')
            items=completion('import Sys');check(any(x['label']=='System.IO' for x in items),'partial import prefix supported')
            items=completion('import System.Threading.');check([x['label'] for x in items]==['System.Threading.Tasks'],'nested standard import supported')
            items=completion('import Demo.');check(any(x['label']=='Demo.Utility' for x in items),'project namespace available with dotted prefix')
            # New unsaved files are included by the compiler's source override model.
            other=root/'NotSaved.bolt';client.send('textDocument/didOpen',{'textDocument':{'uri':other.as_uri(),'languageId':'bolt','version':1,'text':'namespace Unwritten.Tools; public class Tool {}'}})
            items=completion('import Unw');check(any(x['label']=='Unwritten.Tools' for x in items),'unsaved file contributes namespaces')
            client.send('textDocument/didChange',{'textDocument':{'uri':other.as_uri(),'version':2},'contentChanges':[{'text':'namespace Renamed.Tools; public class Tool {}'}]})
            items=completion('import Unw');check(not items,'renaming unsaved namespace does not leave stale import suggestions')
            items=completion('import Ren');check(any(x['label']=='Renamed.Tools' for x in items),'renamed namespace becomes available')
            # Not module completion inside comments or strings.
            update('// import System.\nstatic class Program{public:void Main(){}}')
            ret=client.request('textDocument/completion',{'textDocument':{'uri':uri},'position':{'line':0,'character':17}})['result']['items']
            check(not any(x.get('kind')==9 for x in ret),'no import completion in line comment')
            def at_marker(snippet):
                source_line,caret=snippet.replace('|',''),snippet.index('|')
                prefix='static class Program{public:void Main(){string s=""; '
                update(prefix+source_line+' }}')
                return client.request('textDocument/completion',{'textDocument':{'uri':uri},
                    'position':{'line':0,'character':len(prefix)+caret}})['result']['items']
            for snippet in ('/* import System.| */','/* open block|','s = "import System.|";','s = "open|',"char c='a|';",
                            's = $"text|{s.Length}";'):
                check(not at_marker(snippet),'no code completion inside '+snippet)
            for snippet in ('s = "closed".|Trim();','s = $"{s.|Length}";','/* closed */ s.|Trim();'):
                check(any(i['label']=='Length' for i in at_marker(snippet)),'member completion at '+snippet)

            # A different document can change the meaning of unchanged text.
            def standard_kind(name):
                reply=client.request('textDocument/semanticTokens/full',{'textDocument':{'uri':uri}})
                data=reply['result']['data'];line=column=0
                wanted=position(source,name)
                for n in range(0,len(data),5):
                    delta,start,_,kind_id,_=data[n:n+5]
                    line+=delta;column=start if delta else column+start
                    if (line,column)==(wanted['line'],wanted['character']):return kind_id
                return None
            client.send('textDocument/didChange',{'textDocument':{'uri':other.as_uri(),'version':3},
                        'contentChanges':[{'text':'public class Paint {}'}]})
            update('static class Program{public:void Main(){ Paint item; }}')
            old_kind=standard_kind('Paint')
            check(old_kind is not None and standard_kind('Paint')==old_kind,'repeat standard color query agrees')
            client.send('textDocument/didChange',{'textDocument':{'uri':other.as_uri(),'version':4},
                        'contentChanges':[{'text':'public struct Paint {}'}]})
            new_kind=standard_kind('Paint')
            check(new_kind is not None and new_kind!=old_kind and kind('Paint')=='struct',
                  'editing another document invalidates cached semantic colors')

            broken='static class Program{public: void Broken(){ int n = ; } Paint Echo(Paint p){return p;} }'
            check(update(broken) and kind('Paint')=='struct','broken source resolves its signature against another document')
            def paint_definition():
                result=client.request('textDocument/definition',{'textDocument':{'uri':uri},'position':position(source,'Paint')})
                return result['result'][0]
            dependency='#if Debug\npublic class Paint {}\n#else\npublic struct Paint {}\n#endif\n'
            client.send('textDocument/didChange',{'textDocument':{'uri':other.as_uri(),'version':5},
                        'contentChanges':[{'text':dependency}]})
            client.barrier()
            def wire_colors(path):
                return client.request('textDocument/semanticTokens/full',{'textDocument':{'uri':path.as_uri()}})['result']['data']
            painted=wire_colors(file)
            check(kind('Paint')=='class' and paint_definition()['range']['start']==position(dependency,'Paint'),
                  'a dependency edit refreshes recovery bindings and declaration locations')
            wire_colors(other)
            check(wire_colors(file)==painted,'file-scoped recovery colors agree with the full navigation index')
            check(update(broken.replace('int n = ;','int longer = ;\n')) and kind('Echo')=='method' and
                  paint_definition()['range']['start']==position(dependency,'Paint'),
                  'length-changing multiline edits retain declarations after a broken method')
            client.send('workspace/didChangeConfiguration',{'settings':{'bolt':{'profile':'Release'}}})
            client.barrier()
            check(kind('Paint')=='struct' and paint_definition()['range']['start']==position(dependency,'Paint',1),
                  'changing profile during a syntax error selects the new active declaration')

            # Later ranges are relative to earlier edits. A malformed or stale
            # notification between them must leave the preceding snapshot intact.
            update('static class Program{public:void Main(){ int x = 1; Print(x); }}')
            def ranged(v,at,end,text):
                client.send('textDocument/didChange',{'textDocument':{'uri':uri,'version':v},
                            'contentChanges':[{'range':{'start':at,'end':end},'text':text}]})
            start=position(source,'x =')
            ranged(version+1,start,dict(start,character=start['character']+1),'value')
            ranged(version+2,{'line':9,'character':0},{'line':9,'character':0},'invalid')
            ranged(version,start,start,'stale')
            updated=source.replace('x =','value =')
            ref=position(updated,'Print(x)',inner=6)
            ranged(version+3,ref,dict(ref,character=ref['character']+1),'value')
            reply=client.request('textDocument/definition',{'textDocument':{'uri':uri},'position':ref})
            check(reply['result'][0]['range']['start']==start and
                  client.latest('textDocument/publishDiagnostics',uri)['version']==version+3 and
                  not client.latest('textDocument/publishDiagnostics',uri)['diagnostics'],
                  'queued dependent range edits survive malformed and stale versions before a read')

            probe=position(source,'int x')
            def replace_type(v,old,new):
                ranged(v,probe,dict(probe,character=probe['character']+len(old)),new)
            replace_type(version+4,'int','long')
            query_id='intermediate-snapshot'
            client.send('textDocument/hover',{'textDocument':{'uri':uri},
                        'position':dict(probe,character=probe['character']+6)},query_id)
            replace_type(version+5,'long','int')
            client.barrier()
            hover=next(item['result'] for item in client.history if item.get('id')==query_id)
            check('long value' in hover['contents']['value'] and
                  client.latest('textDocument/publishDiagnostics',uri)['version']==version+5,
                  'a queued read observes the version between two edits')
        finally:client.stop()
    print(f'{passed} editor resilience/import checks passed')
if __name__=='__main__':main()

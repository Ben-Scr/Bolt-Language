// Included inside Server. The three editor clients use these pages in the same
// order as overloadDefinitions, including when a call is ambiguous.
    std::string declaration_comment(const Location& at)const {
        if(at.file.empty()||(at.file.starts_with("<")&&!at.file.starts_with("<bolt-stdlib>/")))return {};
        const auto& file=location_file(at.file);
        if(!file.tokens)file.tokens=lex(file.text);
        const auto& tokens=*file.tokens;
        const auto offset=file.lines.bounds(file.text,at).first;
        auto it=std::lower_bound(tokens.begin(),tokens.end(),offset,[](const LexToken& t,std::size_t n){return t.start<n;});
        if(it==tokens.end()||it->start!=offset)return {};
        auto before=it->start;
        std::vector<std::string> parts;
        while(it!=tokens.begin()){
            const auto& t=*--it;
            auto gap=std::string_view(file.text).substr(t.start+t.length,before-t.start-t.length);
            if(std::count(gap.begin(),gap.end(),'\n')>1)break;
            before=t.start;
            if(t.kind!="comment"){
                if(!parts.empty()||t.text==";"||t.text=="}"||t.text=="{"||t.text==":"||t.text=="#")break;
                continue;
            }
            const auto start=file.text.rfind('\n',t.start);
            const auto line_start=start==file.text.npos?0:start+1;
            auto prefix=std::string_view(file.text).substr(line_start,t.start-line_start);
            if(!line_start&&prefix.starts_with("\xef\xbb\xbf"))prefix.remove_prefix(3);
            if(prefix.find_first_not_of(" \t\r")!=prefix.npos)break;
            std::string_view body=t.text;
            if(body.starts_with("//"))body.remove_prefix(body.starts_with("///")?3:2);
            else {
                if(!body.ends_with("*/"))break;
                body=body.substr(2,body.size()-4);
                if(body.starts_with('*'))body.remove_prefix(1);
            }
            std::string part;
            while(!body.empty()){
                auto end=body.find('\n');
                auto line=body.substr(0,end);
                auto trim=[](std::string_view s){
                    auto first=s.find_first_not_of(" \t\r");
                    return first==s.npos?std::string_view{}:s.substr(first,s.find_last_not_of(" \t\r")-first+1);
                };
                line=trim(line);
                if(t.text.starts_with("/*")&&line.starts_with('*'))line=trim(line.substr(1));
                if(!part.empty())part+='\n';
                part+=line;
                if(end==body.npos)break;
                body.remove_prefix(end+1);
            }
            while(!part.empty()&&part.back()=='\n')part.pop_back();
            parts.push_back(std::move(part));
        }
        std::string result;
        for(auto p=parts.rbegin();p!=parts.rend();++p){if(!result.empty())result+='\n';result+=*p;}
        return result;
    }

    bool hover_namespace(const std::string& file,const std::vector<LexToken>& tokens,std::size_t i)const {
        if(i+1==tokens.size()||tokens[i+1].text!=".")return false;
        const auto* program=completion_program(file);
        if(!program)return false;
        auto start=i;
        while(start>=2&&tokens[start-1].text=="."&&EditorContext::is_name(tokens[start-2]))start-=2;
        std::string prefix;
        for(auto n=start;n<=i;++n)prefix+=tokens[n].text;
        return editor_namespace_exists(*program,prefix);
    }

    J method_page(const std::string& file,std::string label,const std::string& name,std::string owner,const Location& at,bool constructor=false,
                  std::string owner_kind="class")const {
        if(owner.starts_with("@Global"))owner_kind="namespace";
        if(owner=="@Global")owner.clear();
        else if(owner.starts_with("@Global."))owner.erase(0,8);
        // Locate the callable before its generic arguments, even if its name
        // also occurs in the return type or one of its constraints.
        auto tokens=lex(label);
        auto open=std::find_if(tokens.begin(),tokens.end(),[](const auto& t){return t.text=="(";});
        auto ident=open;
        if(ident!=tokens.begin()&&ident!=tokens.end()){
            --ident;
            if(ident->text==">"){
                int depth=1;
                while(ident!=tokens.begin()&&depth){--ident;if(ident->text==">")++depth;else if(ident->text=="<")--depth;}
                if(ident!=tokens.begin())--ident;
            }
        }
        auto name_at=ident!=tokens.end()?ident->start:label.size();
        const auto owner_start=name_at;
        if(ident!=tokens.end()&&ident->text==name&&!owner.empty()){
            auto prefix=owner+".";
            if(constructor){auto dot=owner.rfind('.');prefix=dot==owner.npos?"":owner.substr(0,dot+1);}
            label.insert(name_at,prefix);name_at+=prefix.size();
        }
        label+=';';
        A runs;
        tokens=lex(label);
        std::set<std::size_t> parameter_names;
        std::set<std::string> generics;
        bool in_parameters=false,default_value=false;
        int nested=0;
        for(std::size_t i=0;i<tokens.size();++i){
            const auto& t=tokens[i];
            if(t.start<=name_at)continue;
            if(!in_parameters){
                if(t.text=="(")in_parameters=true;
                else if(t.kind.empty())generics.insert(t.text);
                continue;
            }
            if(!nested&&(t.text=="="||t.text==","||t.text==")")){
                if(!default_value&&i&&tokens[i-1].kind.empty())parameter_names.insert(i-1);
                if(t.text==")")break;
                default_value=t.text=="=";
            }else if(t.text=="("||t.text=="["||t.text=="{"||(t.text=="<"&&!default_value))++nested;
            else if(nested&&(t.text==")"||t.text=="]"||t.text=="}"||t.text==">"))--nested;
        }
        for(std::size_t i=0,previous=0;i<tokens.size();++i){
            const auto& t=tokens[i];
            if(t.start>previous)runs.emplace_back(A{label.substr(previous,t.start-previous),""});
            auto kind=t.kind;
            if(t.start==name_at)kind=constructor?owner_kind:"method";
            else if(kind=="type"||t.text=="void")kind="boltPrimitive";
            else if(kind.empty()){
                if(!constructor&&t.start>=owner_start&&i+2<tokens.size()&&tokens[i+1].text=="."&&tokens[i+2].start==name_at)
                    kind=owner_kind;
                else if(parameter_names.contains(i))kind="parameter";
                else if(generics.contains(t.text))kind="typeParameter";
                else if(hover_namespace(file,tokens,i))kind="namespace";
                else kind="type";
            }
            runs.emplace_back(A{t.text,kind});
            previous=t.start+t.length;
        }
        return O{{"signature",label},{"runs",std::move(runs)},{"comment",declaration_comment(at)}};
    }

    J symbol_card(const std::string& file,const Symbol& symbol,std::string label,const J& size)const {
        const auto& kind=symbol.category;
        const bool type=kind=="class"||kind=="struct"||kind=="interface"||kind=="enum";
        std::vector<std::string> parameters;
        if(type){
            label=kind+" "+symbol.type;
            if(const auto* program=completion_program(file);program&&generic_suffix(symbol.type)==std::string::npos){
                if(const auto* c=program->find_class(symbol.type)){
                    parameters=c->generic_parameters;
                    if(!c->pack_parameter.empty())parameters.push_back(c->pack_parameter+"...");
                    if(!parameters.empty()){
                        label+='<';
                        for(const auto& p:parameters){if(label.back()!='<')label+=", ";label+=p;}
                        label+='>';
                    }
                }
            }
        }else if(kind=="enumMember")label=symbol.owner+"."+symbol.name;
        else if(kind=="concept")label="concept "+symbol.name;
        const auto tokens=lex(label);
        A runs;
        std::size_t previous=0;
        for(std::size_t i=0;i<tokens.size();++i){
            const auto& t=tokens[i];
            if(t.start>previous)runs.emplace_back(A{label.substr(previous,t.start-previous),""});
            auto color=t.kind;
            if(color=="type")color="boltPrimitive";
            if(color.empty()){
                if(hover_namespace(file,tokens,i))color="namespace";
                else if(std::find(parameters.begin(),parameters.end(),t.text)!=parameters.end())color="typeParameter";
                else if(t.text==symbol.name||((type||kind=="concept")&&i&&tokens[i-1].text=="."))color=kind;
                else color="type";
            }
            runs.emplace_back(A{t.text,color});
            previous=t.start+t.length;
        }
        std::string layout;
        if(size["sizeBytes"].is_integer()){
            const auto n=size["sizeBytes"].integer();
            layout=std::to_string(n)+(n==1?" byte":" bytes");
        }
        if(auto note=size["sizeNote"].string();!note.empty())layout+=layout.empty()?note:" ("+note+")";
        auto comment=kind=="parameter"||kind=="typeParameter"?"":declaration_comment(symbol.at);
        return O{{"kind",kind},{"signature",label},{"runs",std::move(runs)},{"comment",comment},{"layout",layout}};
    }

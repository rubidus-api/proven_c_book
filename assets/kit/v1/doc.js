(function(){
if(window.__docKit)return;window.__docKit=1;
var KEY='doc-read';
var WORDS={"en":{"lang_lbl":"Language","other":"\ud55c\uad6d\uc5b4","set_w":"Text width","w_960":"960","w_fit":"Fit the window","set_layout":"Layout","lay_auto":"Auto","lay_desktop":"PC","lay_mobile":"Mobile","set_theme":"Theme","th_auto":"System","th_light":"Light","th_dark":"Dark","set_colors":"Colours","c_fg":"Text","c_bg":"Background","c_link":"Link","set_note":"Settings are kept in this browser only.","toc_full":"Detailed contents","pdf":"PDF","l_home":"All projects","l_repos":"All repos"},"ko":{"lang_lbl":"\uc5b8\uc5b4","other":"English","set_w":"\ubcf8\ubb38 \ud3ed","w_960":"960","w_fit":"\ucc3d\uc5d0 \ub9de\ucda4","set_layout":"\ubc30\uce58","lay_auto":"\uc790\ub3d9","lay_desktop":"PC","lay_mobile":"\ubaa8\ubc14\uc77c","set_theme":"\ud14c\ub9c8","th_auto":"\uc2dc\uc2a4\ud15c","th_light":"\ubc1d\uac8c","th_dark":"\uc5b4\ub461\uac8c","set_colors":"\uc0c9","c_fg":"\uae00\uc790","c_bg":"\ubc30\uacbd","c_link":"\ub9c1\ud06c","set_note":"\uc124\uc815\uc740 \uc774 \ube0c\ub77c\uc6b0\uc800\uc5d0\ub9cc \uc800\uc7a5\ub41c\ub2e4.","toc_full":"\uc0c1\uc138 \ucc28\ub840","pdf":"PDF","l_home":"\uc804\uccb4 \uc0ac\uc774\ud2b8","l_repos":"\uc800\uc7a5\uc18c \ubaa9\ub85d"}};
var D={};try{var de=document.getElementById('doc-data');if(de)D=JSON.parse(de.textContent);}catch(e){}
var W={},k,src=D.words||{},own=WORDS[D.lang]||{};
for(k in WORDS.en)W[k]=own[k]!==undefined?own[k]:(src[k]!==undefined?src[k]:WORDS.en[k]);
function esc(s){return String(s==null?'':s).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;').replace(/"/g,'&quot;');}
function seg(attr,vals){return vals.map(function(v){return '<button type="button" class="segb" data-'+attr+'="'+v[0]+'">'+esc(W[v[1]])+'</button>';}).join('');}
function settings(){
  return '<div class="setbox" id="setbox">'
   +'<div class="setrow"><span class="setlbl">'+esc(W.lang_lbl)+'</span>'
   +'<span class="seg"><a class="segb" href="'+esc(D.other||'')+'">'+esc(W.other)+'</a></span></div>'
   +'<div class="setrow"><span class="setlbl">'+esc(W.set_w)+'</span><span class="seg" id="s-width">'
   +seg('width',[['960','w_960'],['fit','w_fit']])+'</span></div>'
   +'<div class="setrow"><span class="setlbl">'+esc(W.set_layout)+'</span><span class="seg" id="s-layout">'
   +seg('layout',[['auto','lay_auto'],['desktop','lay_desktop'],['mobile','lay_mobile']])+'</span></div>'
   +'<div class="setrow"><span class="setlbl">'+esc(W.set_theme)+'</span><span class="seg">'
   +seg('theme',[['auto','th_auto'],['light','th_light'],['dark','th_dark']])+'</span></div>'
   +(D.colors===false?'':'<div class="setrow"><span class="setlbl">'+esc(W.set_colors)+'</span>'
     +'<label class="col"><span>'+esc(W.c_fg)+'</span><input type="color" id="s-fg"></label>'
     +'<label class="col"><span>'+esc(W.c_bg)+'</span><input type="color" id="s-bg"></label>'
     +'<label class="col"><span>'+esc(W.c_link)+'</span><input type="color" id="s-link"></label></div>')
   +'<p class="setnote">'+esc(W.set_note)+'</p></div>';
}
function tools(){
  var t='<span class="ver">'+esc(D.ver)+'</span>';
  if(D.toc_full)t+='<a class="tool" href="'+esc(D.toc_full)+'">\u25a4 '+esc(W.toc_full)+'</a>';
  if(D.pdf)t+='<a class="tool" href="'+esc(D.pdf)+'">\u2913 '+esc(W.pdf)+'</a>';
  t+='<a class="tool" href="'+esc(D.repo)+'" title="'+esc(D.t_repo)+'">Git</a>';
  t+='<a class="tool" href="'+esc(D.home)+'" title="'+esc(D.t_home)+'">\u2302 '+esc(W.l_home)+'</a>';
  t+='<a class="tool" href="'+esc(D.repos)+'" title="'+esc(D.t_repos)+'">\u2261 '+esc(W.l_repos)+'</a>';
  (D.links||[]).forEach(function(l){t+='<a class="tool" href="'+esc(l[1])+'">'+esc(l[0])+'</a>';});
  return '<div class="tools">'+t+'</div>';
}
var hp=document.getElementById('here-panel');
if(hp&&!document.getElementById('setbox'))hp.insertAdjacentHTML('afterbegin',settings()+tools());
(function(){var b=document.querySelector('.menu-btn'),p=document.getElementById('here-panel');function open(o){if(!p)return;p.hidden=!o;if(b)b.setAttribute('aria-expanded',o);}if(b)b.addEventListener('click',function(){open(p.hidden);});if(p)p.addEventListener('click',function(e){if(e.target.tagName==='A'&&e.target.getAttribute('href').charAt(0)==='#')open(false);});document.addEventListener('keydown',function(e){if(e.key==='Escape'&&p&&!p.hidden){open(false);if(b)b.focus();}});document.addEventListener('click',function(e){if(p&&!p.hidden&&!p.contains(e.target)&&!(b&&b.contains(e.target)))open(false);});var bk=document.querySelector('.bar .back');if(bk)bk.addEventListener('click',function(e){if(history.length>1&&document.referrer){e.preventDefault();history.back();}});var box=document.getElementById('setbox');if(!box)return;var r=document.documentElement;function load(){try{return JSON.parse(localStorage.getItem('doc-read')||'{}');}catch(e){return {};}}function save(s){try{localStorage.setItem('doc-read',JSON.stringify(s));}catch(e){}}function css(n){return getComputedStyle(r).getPropertyValue(n).trim();}function col(i,v){var e=document.getElementById(i);if(e)e.value=v;}function paint(){var s=load();var t=s.theme||'auto',w=s.width==='fit'?'fit':'960';[].forEach.call(box.querySelectorAll('.segb[data-theme]'),function(x){x.setAttribute('aria-pressed',x.dataset.theme===t);});[].forEach.call(box.querySelectorAll('.segb[data-width]'),function(x){x.setAttribute('aria-pressed',x.dataset.width===w);});var ly=s.layout||'auto';[].forEach.call(box.querySelectorAll('.segb[data-layout]'),function(x){x.setAttribute('aria-pressed',x.dataset.layout===ly);});col('s-fg',s.fg||hex(css('--fg')));col('s-bg',s.bg||hex(css('--bg')));col('s-link',s.link||hex(css('--link')));}function hex(v){var m=v.match(/^rgba?\((\d+)[ ,]+(\d+)[ ,]+(\d+)/);if(!m)return v.charAt(0)==='#'?v:'#000000';return '#'+[1,2,3].map(function(i){return ('0'+parseInt(m[i],10).toString(16)).slice(-2);}).join('');}paint();if(b)b.addEventListener('click',function(){setTimeout(paint,0);});[].forEach.call(box.querySelectorAll('.segb[data-width]'),function(x){x.addEventListener('click',function(){var s=load();if(x.dataset.width==='fit'){s.width='fit';r.setAttribute('data-measure','fit');}else{delete s.width;r.removeAttribute('data-measure');}save(s);setTimeout(paint,0);});});[].forEach.call(box.querySelectorAll('.segb[data-layout]'),function(x){x.addEventListener('click',function(){var s=load(),v=x.dataset.layout;if(v==='auto'){delete s.layout;r.removeAttribute('data-layout');}else{s.layout=v;r.setAttribute('data-layout',v);}save(s);var m=document.querySelector('meta[name=viewport]');var want=v==='desktop'?'width=1100':'width=device-width, initial-scale=1';if(m&&m.getAttribute('content')!==want)location.reload();else setTimeout(paint,0);});});[].forEach.call(box.querySelectorAll('.segb[data-theme]'),function(x){x.addEventListener('click',function(){var s=load();s.theme=x.dataset.theme;delete s.fg;delete s.bg;delete s.link;save(s);['--fg','--bg','--link'].forEach(function(n){r.style.removeProperty(n);});if(s.theme==='auto')r.removeAttribute('data-theme');else r.setAttribute('data-theme',s.theme);setTimeout(paint,0);});});[['s-fg','--fg','fg'],['s-bg','--bg','bg'],['s-link','--link','link']].forEach(function(a){var e=document.getElementById(a[0]);if(e)e.addEventListener('input',function(){var s=load();s[a[2]]=this.value;save(s);r.style.setProperty(a[1],this.value);});});})();
(function(){
  var q=document.getElementById('q'), out=document.getElementById('qr');
  if(!q||!out) return;
  var data=null, NONE=D.search_none||'';
  function esc(s){var d=document.createElement('div');d.textContent=s;return d.innerHTML;}
  function run(){
    var v=q.value.trim().toLowerCase();
    out.innerHTML='';
    if(!v||!data) return;
    var hits=[];
    for(var i=0;i<data.length && hits.length<40;i++){
      if(data[i][0].toLowerCase().indexOf(v)>=0) hits.push(data[i]);
    }
    if(!hits.length){ out.innerHTML='<li>'+NONE+'</li>'; return; }
    out.innerHTML=hits.map(function(h){
      return '<li><a href="'+h[1]+'">'+esc(h[0])+'</a>'+
             (h[2]?'<span class="where">'+esc(h[2])+'</span>':'')+'</li>';
    }).join('');
  }
  q.addEventListener('input',function(){
    if(data){ run(); return; }
    fetch('search-index.json').then(function(r){return r.json();})
      .then(function(j){ data=j; run(); })
      .catch(function(){ out.innerHTML='<li>'+NONE+'</li>'; });
  });
})();

if(document.getElementById('cur-clause'))(function(){
  var body=document.body, side=document.getElementById('contents');
  var links=[].slice.call(document.querySelectorAll('#contents a'));
  var chapters=links.filter(function(a){return a.parentNode.classList.contains('tf-ch')||a.parentNode.tagName==='H4';});
  var narrow=function(){return side&&getComputedStyle(side).position==='fixed';};
  var toc=document.querySelector('.bar .nb.toc');
  if(toc)toc.addEventListener('click',function(e){
    if(narrow()){e.preventDefault();body.classList.toggle('toc-open');}
    else{e.preventDefault();var q=side.querySelector('input');if(q)q.focus();}});
  if(side)side.addEventListener('click',function(e){if(e.target.closest('a'))body.classList.remove('toc-open');});
  var q=side&&side.querySelector('input');
  if(q)q.addEventListener('input',function(){var s=q.value.trim().toLowerCase();
    links.forEach(function(a){a.style.display=!s||a.textContent.toLowerCase().indexOf(s)>=0?'':'none';});});
  var cur=document.getElementById('cur-clause'), prev=document.querySelector('.bar .nb.prev'),
      next=document.querySelector('.bar .nb.next');
  function setBtn(el,a){if(!el)return;if(a){el.setAttribute('href',a.getAttribute('href'));el.classList.remove('off');
    el.removeAttribute('aria-hidden');}else{el.removeAttribute('href');el.classList.add('off');el.setAttribute('aria-hidden','true');}}
  function mark(a){
    links.forEach(function(x){x.classList.remove('here');});a.classList.add('here');
    if(cur)cur.textContent=a.textContent.replace(/\s+/g,' ').trim();
    var ch=a;for(var i=links.indexOf(a);i>=0;i--){if(chapters.indexOf(links[i])>=0){ch=links[i];break;}}
    var k=chapters.indexOf(ch);setBtn(prev,chapters[k-1]);setBtn(next,chapters[k+1]);
    if(side&&!narrow()){var r=a.getBoundingClientRect(),sr=side.getBoundingClientRect();
      if(r.top<sr.top+20||r.bottom>sr.bottom-20)side.scrollTop+=r.top-sr.top-sr.height/3;}}
  var byId={};links.forEach(function(a){byId[a.getAttribute('href').slice(1)]=a;});
  if(chapters[0])setBtn(next,chapters[0]);
  if('IntersectionObserver' in window){
    var io=new IntersectionObserver(function(es){es.forEach(function(e){
      if(!e.isIntersecting)return;var a=byId[e.target.parentNode.id];if(a)mark(a);});},
      {rootMargin:'-15% 0px -75% 0px'});
    document.querySelectorAll('section.clause > h2, section.subclause > h3').forEach(function(h){io.observe(h);});}
})();

})();

/* Log page (http://skyframe.local/log): SkyFrame's log, live, for when the serial cable can't
   reach. Also how the previous run ended (its last lines, kept through a crash or restart) and
   the last saved crash with its backtrace. Text comes from skyframe_log; saved Wi-Fi names are
   already blanked there. */
#include "skyframe_portal.h"
#include "skyframe_log.h"
#include "skyframe_update.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK (16 * 1024)   /* most text sent per request; the page asks again at once for more */

static const char page_html[] =
"<style>main{max-width:1100px}"
".log{font:13px/1.45 ui-monospace,Consolas,Menlo,monospace;background:#071016;color:#cfe3ec;border-radius:12px;"
"padding:10px 12px;height:62vh;overflow:auto;white-space:pre-wrap;overflow-wrap:anywhere;margin-top:10px}"
".log.short{height:auto;max-height:45vh}.log:empty:before{content:attr(data-empty);color:#8b949e}"
".lE{color:#ff7b72}.lW{color:#e3b341}.lI{color:#7ee787}.lD,.lV{color:#8b949e}.gap{color:#8b949e;font-style:italic}"
".tools{display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin-top:10px}"
".tools input[type=search]{display:inline-block;flex:1;width:auto;min-width:150px;margin:0;min-height:40px;padding:6px 10px}"
".tools .chk{margin:0}code{overflow-wrap:anywhere;font-size:14px}"
"#st{font-weight:600}#st.err{color:var(--bad)}</style>"
"<section class=card><h2>Log</h2><p class=sub id=st>Connecting&hellip;</p>"
"<div class=tools><button class='sm alt' id=pz>Pause</button><button class='sm alt' id=dl>Download</button>"
"<button class='sm alt' id=cp>Copy</button>"
"<label class=chk><input type=checkbox id=ew>Errors and warnings only</label>"
"<input type=search id=q placeholder='Find' aria-label='Show only lines with'></div>"
"<div class=log id=log data-empty='Nothing logged yet'></div>"
"<p class=hint>Saved Wi-Fi names show as &lt;Wi-Fi&gt;. The same log is on the USB serial port: plug the "
"native USB connector into a computer and open SkyFrame's port (for example "
"<code>idf.py -p COM5 monitor</code>); it starts from the beginning each time it is opened.</p></section>"
"<section class=card><h2>How the last run ended</h2><p class=sub id=ended></p>"
"<div class='log short' id=prev data-empty='Nothing kept: SkyFrame was switched on (a power cut clears it).'></div></section>"
"<section class=card><h2>Last crash</h2><p class=sub id=cs>Looking&hellip;</p><div class='log short' id=crash hidden></div>"
"<div class=tools id=cx hidden><button class='sm alt' id=clr>Clear</button></div>"
"<p class=hint id=a2l hidden>To see where it happened: in the ESP-IDF terminal, in the project folder, with the build "
"of that version, run<br><code id=cmd></code></p></section>"
"<script>"
"const $=i=>document.getElementById(i),L=$('log'),S=$('st'),Q=$('q'),EW=$('ew');"
"let boot=0,next=0,paused=false,busy=false,part='',all=[];"
"const ANSI=/\\x1b\\[[0-9;]*m/g,MAX=20000,SHOWN=4000;"
"function lvl(t){const m=/^([EWIDV]) \\(/.exec(t);return m?m[1]:''}"
"function wanted(t){const l=lvl(t),q=Q.value.toLowerCase();return(!EW.checked||l=='E'||l=='W')&&(!q||t.toLowerCase().includes(q))}"
"function row(t,c){const d=document.createElement('div');d.className=c||(lvl(t)?'l'+lvl(t):'');d.textContent=t||' ';return d}"
"function lines(text){return text.split('\\n').map(t=>t.replace(ANSI,'').replace(/\\r$/,''))}"
"function paint(el,text){el.textContent='';const f=document.createDocumentFragment();"
"for(const t of lines(text))if(t)f.appendChild(row(t));el.appendChild(f)}"
"function bottom(){return L.scrollTop+L.clientHeight>=L.scrollHeight-40}"
"function add(text,gap){const end=bottom(),f=document.createDocumentFragment();"
"if(gap){all.push('['+gap+']');f.appendChild(row('['+gap+']','gap'))}"
"const ls=lines(part+text);part=ls.pop();"
"for(const t of ls){all.push(t);if(wanted(t))f.appendChild(row(t))}"
"L.appendChild(f);if(all.length>MAX)all.splice(0,all.length-MAX);"
"while(L.childElementCount>SHOWN)L.firstChild.remove();if(end)L.scrollTop=L.scrollHeight}"
"function redraw(){L.textContent='';const f=document.createDocumentFragment();"
"for(const t of all.slice(-MAX))if(wanted(t))f.appendChild(row(t,t[0]=='['&&!lvl(t)?'gap':''));"
"L.appendChild(f);while(L.childElementCount>SHOWN)L.firstChild.remove();L.scrollTop=L.scrollHeight}"
"function ago(s){return s<60?s+' s':s<3600?Math.floor(s/60)+' min':Math.floor(s/3600)+' h '+Math.floor(s/60%60)+' min'}"
"function say(t,bad){S.textContent=t;S.className='sub'+(bad?' err':'')}"
"async function poll(){if(busy||paused)return;busy=true;"
"try{const r=await fetch('/api/log?from='+next+'&boot='+boot,{cache:'no-store'});if(!r.ok)throw 0;"
"const h=(r.headers.get('X-Log')||'').split(' ').map(Number),t=await r.text();"
"if(boot&&h[0]!=boot){say('SkyFrame restarted: loading the new run\\u2026');setTimeout(()=>location.reload(),2000);return}"
"const gap=h[1]>next?(next?(h[1]-next)+' bytes missed: they were no longer kept':'earlier lines are no longer kept'):'';"
"boot=h[0];next=h[2];add(t,gap);"
"say('Live \\u2022 v'+VER+' \\u2022 running for '+ago(h[4])+' \\u2022 '+Math.round(h[3]/1024)+' KB logged');"
"busy=false;if(h[2]<h[3])return poll()}"
"catch(e){say('SkyFrame isn\\u2019t answering (restarting?); trying again\\u2026',true)}busy=false}"
"$('pz').onclick=e=>{paused=!paused;e.target.textContent=paused?'Resume':'Pause';if(paused)say('Paused');else poll()};"
"EW.onchange=redraw;Q.oninput=redraw;"
"function text(){return all.join('\\n')+'\\n'}"
"$('dl').onclick=()=>{const a=document.createElement('a'),d=new Date(),p=n=>String(n).padStart(2,'0');"
"a.href=URL.createObjectURL(new Blob([text()],{type:'text/plain'}));"
"a.download='skyframe-log-'+d.getFullYear()+p(d.getMonth()+1)+p(d.getDate())+'-'+p(d.getHours())+p(d.getMinutes())+'.txt';"
"a.click();setTimeout(()=>URL.revokeObjectURL(a.href),5000)};"
/* The clipboard API needs https; a hidden text box works on plain http. */
"$('cp').onclick=e=>{const b=e.target,x=document.createElement('textarea');x.value=text();x.style.position='fixed';"
"x.style.opacity='0';document.body.appendChild(x);x.select();let ok=false;try{ok=document.execCommand('copy')}catch(_){}"
"x.remove();b.textContent=ok?'Copied':'Couldn\\u2019t copy';setTimeout(()=>b.textContent='Copy',2000)};"
"fetch('/api/log?part=previous',{cache:'no-store'}).then(async r=>{const t=await r.text();"
"$('ended').textContent=t?'Ended with: '+(r.headers.get('X-Ended')||'unknown')+'. Its last lines:':'';paint($('prev'),t);"
"$('prev').scrollTop=1e9}).catch(()=>{});"
"fetch('/api/log?part=crash',{cache:'no-store'}).then(async r=>{const t=await r.text(),pcs=r.headers.get('X-PCs')||'';"
"if(!t){$('cs').textContent='None saved.';return}"
"$('cs').textContent='Saved in flash when it happened (kept until the next crash, or until cleared):';$('crash').hidden=false;$('crash').textContent=t;$('cx').hidden=false;"
"if(pcs){$('cmd').textContent='xtensa-esp32s3-elf-addr2line -pfiaC -e build/SkyFrame.elf '+pcs;$('a2l').hidden=false}})"
".catch(()=>{$('cs').textContent='Couldn\\u2019t read it.'});"
"$('clr').onclick=async()=>{if(!confirm('Clear the saved crash? Its details are gone for good.'))return;"
"try{const r=await fetch('/api/log?part=crash',{method:'POST'});if(!r.ok)throw 0;"
"$('cs').textContent='None saved.';$('crash').hidden=$('cx').hidden=$('a2l').hidden=true}"
"catch(_){alert('Couldn\\u2019t clear it. Try again.')}};"
"poll();setInterval(poll,1000);"
"</script>";

static esp_err_t log_page(httpd_req_t *r)
{
    if (!sf_portal_own_host(r)) return sf_portal_to_own_host(r, "/log");
    sf_portal_page_start(r, "SkyFrame log", SF_TAB_LOG);
    char v[64];
    snprintf(v, sizeof(v), "<script>const VER='%s'</script>", sf_update_version());
    httpd_resp_send_chunk(r, v, HTTPD_RESP_USE_STRLEN);
    httpd_resp_send_chunk(r, page_html, HTTPD_RESP_USE_STRLEN);
    return sf_portal_page_end(r);
}

/* POST /api/log?part=crash: erases the saved crash (the Clear button). */
static esp_err_t log_api_post(httpd_req_t *r)
{
    if (!sf_portal_own_host(r) || !sf_portal_same_origin(r))
        return httpd_resp_send_err(r, HTTPD_403_FORBIDDEN, "Use the log page at skyframe.local/log");
    char q[64] = "", v[16];
    httpd_req_get_url_query_str(r, q, sizeof(q));
    if (httpd_query_key_value(q, "part", v, sizeof(v)) != ESP_OK || strcmp(v, "crash"))
        return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "No such part");
    if (!sf_update_crash_clear()) return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "Couldn't clear it");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    return httpd_resp_sendstr(r, "OK");
}

/* /api/log?from=N&boot=B: this run's text from position N (from the start if B isn't this
   run), with "X-Log: boot start next end uptime_s". ?part=previous: the previous run's last
   lines (X-Ended: why it ended). ?part=crash: the saved crash (X-PCs: its backtrace). */
static esp_err_t log_api(httpd_req_t *r)
{
    if (!sf_portal_own_host(r)) return httpd_resp_send_err(r, HTTPD_403_FORBIDDEN, "Open the log at skyframe.local/log");
    char q[96] = "", v[24];
    httpd_req_get_url_query_str(r, q, sizeof(q));
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    if (httpd_query_key_value(q, "part", v, sizeof(v)) == ESP_OK) {
        if (!strcmp(v, "previous")) {
            size_t n = 0;
            const char *t = sf_log_previous(&n);
            char ended[64];
            snprintf(ended, sizeof(ended), "%s", sf_log_ended());
            httpd_resp_set_hdr(r, "X-Ended", ended);
            return httpd_resp_send(r, t ? t : "", t ? (ssize_t)n : 0);
        }
        if (!strcmp(v, "crash")) {
            char *text = heap_caps_malloc(1024, MALLOC_CAP_SPIRAM);
            char pcs[200];
            if (!text) return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "No memory");
            if (!sf_update_crash_report(text, 1024, pcs, sizeof(pcs))) text[0] = pcs[0] = 0;
            if (pcs[0]) httpd_resp_set_hdr(r, "X-PCs", pcs);
            esp_err_t e = httpd_resp_send(r, text, HTTPD_RESP_USE_STRLEN);
            free(text);
            return e;
        }
        return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "No such part");
    }
    uint64_t from = 0;
    uint32_t boot = 0;
    if (httpd_query_key_value(q, "from", v, sizeof(v)) == ESP_OK) from = strtoull(v, NULL, 10);
    if (httpd_query_key_value(q, "boot", v, sizeof(v)) == ESP_OK) boot = strtoul(v, NULL, 10);
    if (boot != sf_log_boot_id()) from = 0;   /* a new page, or SkyFrame restarted */
    char *buf = heap_caps_malloc(CHUNK, MALLOC_CAP_SPIRAM);
    if (!buf) return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "No memory");
    uint64_t start;
    size_t n = sf_log_read(from, buf, CHUNK, &start);
    char info[96];
    snprintf(info, sizeof(info), "%lu %llu %llu %llu %lu", (unsigned long)sf_log_boot_id(), (unsigned long long)start,
             (unsigned long long)(start + n), (unsigned long long)sf_log_end(),
             (unsigned long)(esp_timer_get_time() / 1000000));
    httpd_resp_set_hdr(r, "X-Log", info);
    esp_err_t e = httpd_resp_send(r, buf, (ssize_t)n);
    free(buf);
    return e;
}

void sf_log_web_register(httpd_handle_t server)
{
    const httpd_uri_t uris[] = {
        {.uri = "/log", .method = HTTP_GET, .handler = log_page},
        {.uri = "/api/log", .method = HTTP_GET, .handler = log_api},
        {.uri = "/api/log", .method = HTTP_POST, .handler = log_api_post},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) httpd_register_uri_handler(server, &uris[i]);
}

// A4-PDF aus einer HTML-Seite (Anleitungen, MIDI-Tabelle): node tools/make_pdf.js SEITE.html AUS.pdf
const {chromium}=require('playwright');
(async()=>{const [src,out]=process.argv.slice(2);const b=await chromium.launch();const p=await b.newPage();
await p.goto('file://'+src);await p.waitForTimeout(300);
await p.pdf({path:out,format:'A4',preferCSSPageSize:true,printBackground:true,displayHeaderFooter:true,headerTemplate:'<span></span>',
footerTemplate:'<div style="font-size:8px;width:100%;text-align:right;padding-right:16mm;color:#666"><span class="pageNumber"></span> / <span class="totalPages"></span></div>',margin:{top:'16mm',bottom:'15mm',left:'16mm',right:'16mm'}});await b.close();})();

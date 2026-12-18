// Prints report.html to PDF with headless Chromium (Playwright).
//   node report/print_pdf.js report/report.html report/ChessTrie_Technical_Report.pdf
const path = require('path');
const { chromium } = require('playwright');

(async () => {
  const [html, pdf] = process.argv.slice(2);
  const browser = await chromium.launch();
  const page = await browser.newPage();
  await page.goto('file://' + path.resolve(html), { waitUntil: 'networkidle' });
  await page.pdf({
    path: pdf,
    format: 'A4',
    printBackground: true,
    displayHeaderFooter: true,
    headerTemplate: '<span></span>',
    footerTemplate:
      '<div style="font-size:8px;width:100%;text-align:center;color:#888;">' +
      'ChessTrie - Technical Report - page <span class="pageNumber"></span> of ' +
      '<span class="totalPages"></span></div>',
    margin: { top: '16mm', bottom: '18mm', left: '16mm', right: '16mm' },
  });
  await browser.close();
})().catch((e) => { console.error(e); process.exit(1); });

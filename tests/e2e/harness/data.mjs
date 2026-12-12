// The library both walls serve (see the comment above buildDecks in mock-wall.mjs, which copies the testhost's builtInPack).
export const ar = (s) => String(s).replace(/[0-9]/g, (d) => '٠١٢٣٤٥٦٧٨٩'[d]);
export const D = {
  kumayl: { kind: 'dua', id: 'kumayl', title: 'دُعَاءُ كُمَيْل', subtitle: 'مفاتيح الجنان', query: 'كميل', pages: 12 },
  tawassul: { kind: 'dua', id: 'tawassul', title: 'دعاء التوسل', query: 'التوسل', pages: 9 },
  ashura: { kind: 'ziyarah', id: 'ashura', title: 'زيارة عاشوراء', query: 'عاشوراء', pages: 16 },
  duaTotal: 73,
  ziyarahTotal: 2,
};
export const pageText = (n, of) => `الصفحة ${ar(n)} من ${ar(of)}`;

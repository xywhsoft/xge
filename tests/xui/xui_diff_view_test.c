#include "xui_choice_fixture.h"

/* Compare repeated-line alignments against an independent small LCS table.
 * Each side must reconstruct its original sequence, including unmatched gaps. */
static void repeated(void)
{
	srand(7);
	for (int run=0; run<240; ++run) {
		int n=rand()%13, m=rand()%13, dp[13][13]={{0}};
		char a[28]={0}, b[28]={0};
		for (int i=0; i<n; ++i) { a[2*i]='a'+rand()%4; if (i) a[2*i-1]='\n'; }
		for (int j=0; j<m; ++j) { b[2*j]='a'+rand()%4; if (j) b[2*j-1]='\n'; }
		for (int i=1; i<=n; ++i) for (int j=1; j<=m; ++j)
			dp[i][j]=a[2*i-2]==b[2*j-2] ? 1+dp[i-1][j-1] :
				dp[i-1][j]>dp[i][j-1] ? dp[i-1][j] : dp[i][j-1];
		OK(xuiDiffViewSetTexts(w,a,b));
		for (int mode=0; mode<2; ++mode) {
			OK(xuiDiffViewSetMode(w,mode));
			int x=0,y=0,equal=0;
			for (int i=0; i<xuiDiffViewGetRowCount(w); ++i) {
				xui_diff_row_t row;
				OK(xuiDiffViewGetRow(w,i,&row));
				if (row.sLeft) { CHECK(x<n && *row.sLeft==a[2*x]); ++x; CHECK(row.iLeftLine==x); }
				if (row.sRight) { CHECK(y<m && *row.sRight==b[2*y]); ++y; CHECK(row.iRightLine==y); }
				CHECK(row.sLeft || row.sRight);
				if (row.iKind==XUI_DIFF_EQUAL) {
					CHECK(row.iHunk==-1 && !strcmp(row.sLeft,row.sRight));
					++equal;
				} else {
					xui_diff_hunk_t h;
					OK(xuiDiffViewGetHunk(w,row.iHunk,&h));
					CHECK(h.iFirstRow<=i && i<h.iFirstRow+h.iRowCount);
					CHECK(!mode || row.iKind!=XUI_DIFF_REPLACE);
				}
			}
			CHECK(equal==dp[n][m] && x==n && y==m);
		}
	}
}

static void large(void)
{
	enum { N=20000 };
	char *a=malloc(N*2+1), *b=malloc(N*2+1);
	CHECK(a && b);
	for (int i=0; i<N; ++i) { a[2*i]='a'; a[2*i+1]='\n'; }
	a[2*N]=0;
	memcpy(b,a,N*2+1);
	b[2*(N-4)]='b';
	OK(xuiDiffViewSetMode(w,XUI_DIFF_SIDE_BY_SIDE));
	OK(xuiDiffViewSetTexts(w,a,b));
	draw(0);
	CHECK(xuiDiffViewGetHunkCount(w)==1 && !xuiDiffViewIsCoarse(w));
	OK(xuiDiffViewGoToHunk(w,0));
	draw(0);
	CHECK(xuiDiffViewGetSelectedRow(w)==N-4 && xuiListViewGetScroll(xuiDiffViewGetListView(w))>0);
	for (int i=1; i<N; ++i) b[2*i]='b';
	OK(xuiDiffViewSetTexts(w,a,b));
	free(a); free(b);
	CHECK(xuiDiffViewIsCoarse(w) && xuiDiffViewGetHunkCount(w)==1);
	xui_diff_hunk_t h;
	OK(xuiDiffViewGetHunk(w,0,&h));
	CHECK(h.iLeftStart==2 && h.iRightStart==2 && h.iRowCount==N-1);
	draw(0);
}

int main(void)
{
	start();
	xui_diff_view_desc_t cfg={.iSize=sizeof(cfg),.sLeft="A\r\n名称=红色\nB\nold\nC",
		.sRight="A\n名称=绿色\rB\nnew\nextra\nC",.fLineHeight=20};
	OK(xuiDiffViewCreate(ui,&w,&cfg));
	attach(4,4,312,184);
	OK(xuiDiffViewSetOnChange(w,onChange,&changed));
	draw(0);
	CHECK(xuiDiffViewGetHunkCount(w)==2 && xuiDiffViewGetRowCount(w)==6);
	CHECK(xuiDiffViewGetCurrentHunk(w)==-1 && xuiDiffViewGetSelectedRow(w)==-1);
	xui_diff_row_t row;
	OK(xuiDiffViewGetRow(w,1,&row));
	CHECK(row.iKind==XUI_DIFF_REPLACE && row.iLeftStart==7 && row.iLeftEnd==10);
	CHECK(row.iRightStart==7 && row.iRightEnd==10);
	OK(xuiDiffViewGetRow(w,4,&row));
	CHECK(row.iKind==XUI_DIFF_INSERT && !row.sLeft && row.iLeftLine==0 && row.iRightLine==5);
	xui_diff_hunk_t h;
	OK(xuiDiffViewGetHunk(w,1,&h));
	CHECK(h.iFirstRow==3 && h.iRowCount==2 && h.iLeftCount==1 && h.iRightCount==2);
	OK(xuiDiffViewNextHunk(w,1));
	CHECK(xuiDiffViewGetCurrentHunk(w)==1 && !changed);
	OK(xuiDiffViewSetMode(w,XUI_DIFF_UNIFIED));
	CHECK(xuiDiffViewGetRowCount(w)==8 && xuiDiffViewGetCurrentHunk(w)==1);
	CHECK(xuiDiffViewSetMode(w,4)==XUI_ERROR_INVALID_ARGUMENT);
	draw(0);
	xui_widget view=xuiDiffViewGetListView(w);
	OK(xuiSetFocusWidget(ui,view));
	key(XUI_KEY_F7,0);
	CHECK(xuiDiffViewGetCurrentHunk(w)==0 && changed==1);
	key(XUI_KEY_F7,XUI_MOD_SHIFT);
	CHECK(xuiDiffViewGetCurrentHunk(w)==1 && changed==2);
	key(XUI_KEY_RIGHT,0);
	CHECK(xuiDiffViewGetHorizontalOffset(w)==32);
	key(XUI_KEY_HOME,0);
	CHECK(xuiDiffViewGetHorizontalOffset(w)==0);
	CHECK(xuiDiffViewSetHorizontalOffset(w,NAN)==XUI_ERROR_INVALID_ARGUMENT);
	OK(xuiDiffViewSetTexts(w,"a b\n","a\tb"));
	OK(xuiDiffViewSetIgnoreWhitespace(w,1));
	OK(xuiDiffViewGetHunk(w,0,&h));
	CHECK(h.iLeftCount==1 && h.iRightCount==0 && h.iFirstRow==1);
	OK(xuiDiffViewSetIgnoreWhitespace(w,0));
	OK(xuiDiffViewSetTexts(w,NULL,""));
	CHECK(!xuiDiffViewGetRowCount(w) && xuiDiffViewNextHunk(w,0)==XUI_ERROR_NOT_FOUND);
	repeated();
	large();
	finish();
	puts("DiffView passed");
	return 0;
}

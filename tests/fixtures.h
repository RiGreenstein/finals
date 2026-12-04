#pragma once
// Apart from the tests, since qmake misses Q_OBJECT after raw strings.
static const char *Json = R"x({"reportingPeriods":[{"index":"0","gradePeriod":"S1"}],"reportingPeriod":{"gradePeriod":"S1"},"courses":[
 {"period":"2","title":"Biology","staff":"T","marks":[{"markName":"S1","calculatedScoreString":"A-","calculatedScoreRaw":"91.4",
  "gradeCalculationSummary":{"assignmentGradeCalc":[{"type":"Labs","weight":"40%","points":"1,080","pointsPossible":"1,200"},
   {"type":"Tests","weight":"40%","points":"80","pointsPossible":"100"},{"type":"Final Exam","weight":"20%","points":"0","pointsPossible":"0"},{"type":"TOTAL","weight":"100%","points":"0","pointsPossible":"0"}]},
  "assignments":[{"gradebookID":"1","measure":"Lab","type":"Labs","points":"50 Points Possible","score":"Not Graded"},
   {"gradebookID":"2","measure":"Test","type":"Tests","points":"8 / 10"},{"gradebookID":"3","measure":"Practice","type":"Labs","points":"1 / 10","notes":"(Not For Grading)"}]}]},
 {"period":"3","title":"Art","marks":[{"markName":"S1","calculatedScoreString":"N/A","calculatedScoreRaw":"0","assignments":[]}]}]})x";
static const char *Xml = R"x(<Gradebook><ReportingPeriods><ReportPeriod Index="0" GradePeriod="S1"/></ReportingPeriods><ReportingPeriod GradePeriod="S1"/><Courses>
 <Course Period="2" Title="Biology" Staff="T"><Marks><Mark MarkName="S1" CalculatedScoreString="A-" CalculatedScoreRaw="91.4"><GradeCalculationSummary>
 <AssignmentGradeCalc Type="Labs" Weight="40%" Points="1,080" PointsPossible="1,200"/><AssignmentGradeCalc Type="Tests" Weight="40%" Points="80" PointsPossible="100"/>
 <AssignmentGradeCalc Type="Final Exam" Weight="20%" Points="0" PointsPossible="0"/></GradeCalculationSummary>
 <Assignments><Assignment GradebookID="1" Measure="Lab" Type="Labs" Points="50 Points Possible" Score="Not Graded"/><Assignment GradebookID="2" Measure="Test" Type="Tests" Points="8 / 10"/>
 <Assignment GradebookID="3" Measure="Practice" Type="Labs" Points="1 / 10" Notes="(Not For Grading)"/></Assignments></Mark></Marks></Course>
 <Course Period="3" Title="Art"><Marks><Mark MarkName="S1" CalculatedScoreString="N/A" CalculatedScoreRaw="0"><Assignments/></Mark></Marks></Course></Courses></Gradebook>)x";

static const char *Class = R"x({"classId":1,"GradingPeriodName":"S1","isAssignmentWeightingOn":true,
 "classGrades":[{"totalWeightedPercentage":91.4,"calculatedMark":"A-","manualMark":"","maxValue":100}],
 "measureTypes":[{"id":1,"name":"Labs","weight":40},{"id":2,"name":"Tests","weight":40},{"id":3,"name":"Final Exam","weight":20},{"id":9,"name":"Elsewhere","weight":0}],
 "measureTypeGrades":[{"measureTypeId":1,"measureTypeWeight":40,"points":1080,"pointsPossible":1200},{"measureTypeId":2,"measureTypeWeight":40,"points":80,"pointsPossible":100}],
 "gradeBookCategories":[{"id":1,"name":"Normal"},{"id":2,"name":"Extra Credit"},{"id":3,"name":"Not for Grading"}],
 "assignments":[{"gradeBookId":1,"measureTypeId":1,"gradeBookCategoryId":1,"score":null,"isForGrading":true},
  {"gradeBookId":2,"measureTypeId":2,"gradeBookCategoryId":1,"score":"16","maxValue":20,"pointsPossible":10,"category":"Test"},
  {"gradeBookId":3,"measureTypeId":1,"gradeBookCategoryId":3,"score":"1"},{"gradeBookId":4,"measureTypeId":1,"gradeBookCategoryId":2,"score":"3"},
  {"gradeBookId":5,"measureTypeId":1,"hideInPortal":true,"score":"3"}]})x";
static const char *Items = R"x({"responseData":{"data":[{"items":[
 {"itemID":1,"itemType":"GradeBookItem","title":"Lab","due_date":"2026-09-02T08:00:00","points":"","pointsPossible":"50.00"},
 {"itemID":3,"itemType":"GradeBookItem","title":"Practice","points":"1.0000000000","pointsPossible":"10.00"},
 {"itemID":4,"itemType":"GradeBookItem","title":"Bonus","points":"3.0000000000","pointsPossible":"5.00"},
 {"itemID":5,"itemType":"GradeBookItem","title":"Hidden","points":"3","pointsPossible":"5"},{"itemID":6,"itemType":"Announcement"}]}]}})x";
